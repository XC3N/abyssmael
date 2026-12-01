/* SPDX-License-Identifier: MPL-2.0 */
/* SEQ: what plays when. The sixteenth-note clock, the three sequencers (generator, Euclidean, step), the arpeggio,
 * the key drift, and the key and MIDI input queue. It starts notes through the engines (voice_start, voice_release_note)
 * and reads the scene (sc); it makes no sound itself. Built at -O2. */
#include "plat.h"
#include "app.h"
#include "abyssmael.h"

/* a key's note for the render: the main loop queues them, the render plays them */
static kev_t kq[32];
static volatile uint32_t kq_w, kq_r;
void key_event(uint32_t trk, int32_t note, uint32_t vel, uint32_t on)
{
    key_event_c(trk, note, 0, vel, on);
}
void key_event_c(uint32_t trk, int32_t note, int32_t cents, uint32_t vel, uint32_t on)
{
    uint32_t w = kq_w;
    if (note < 12 || note > 115 || w - kq_r >= 32u)
        return;
    kq[w & 31u].trk = (uint8_t)trk;
    kq[w & 31u].note = (uint8_t)note;
    kq[w & 31u].vel = (uint8_t)vel;
    kq[w & 31u].on = (uint8_t)on;
    kq[w & 31u].cents = (int8_t)cents;
    kq_w = w + 1u;
}


static float clk_left;                   /* samples to the next sixteenth */
static uint32_t clk_tick;
motif_t mo[NTRK];
static int8_t hcent[NTRK][8];            /* a held note's cents above its MIDI note */
static uint8_t held[NTRK][8], hlife[NTRK][8], held_n[NTRK], arp_i[NTRK];   /* hlife: ticks left, 0 = until the key is let go */
static int8_t arp_dir[NTRK] = {1, 1, 1, 1, 1};

/* a scale degree's pitch in cents from C0's octave base: degrees past the scale's top go up an octave each */
static int32_t degree_pitch(int32_t deg, int32_t oct)
{
    uint32_t sci = sc.gp[GP_SCALE], len = SCALE_LEN[sci];
    int32_t o = deg >= 0 ? deg / (int32_t)len : -((-deg + (int32_t)len - 1) / (int32_t)len);
    int32_t d = deg - o * (int32_t)len;
    return 100 * (12 * (oct + o + 1) + (int32_t)sc.gp[GP_KEY]) + SCALE_CENT[sci][d];
}
int32_t degree_note(int32_t deg, int32_t oct)
{
    return (degree_pitch(deg, oct) + 50) / 100;
}
int32_t degree_cents(int32_t deg, int32_t oct)
{
    int32_t c = degree_pitch(deg, oct);
    return c - 100 * ((c + 50) / 100);
}

uint32_t track_audible(uint32_t t)
{
    uint32_t i, solo = 0;
    for (i = 0; i < NTRK; i++)
        solo |= sc.tp[i][TP_SOLO];
    return solo ? sc.tp[t][TP_SOLO] : !sc.tp[t][TP_MUTE];
}

/* EUCLID and STEP: where each track is in its pattern (the step played last, for the screen) */
uint8_t seq_pos[NTRK], seq_cur[NTRK];
static int8_t seq_dir[NTRK] = {1, 1, 1, 1, 1};
uint8_t eu_hits_now[NTRK], eu_rot_now[NTRK];
volatile uint32_t seq_step_n[NTRK];
volatile uint8_t rec_mode, rec_dirty;
volatile uint8_t trk_latch[NTRK];        /* the UI's: each track's latch */
static uint8_t lat_prev[NTRK], lat_bits[NTRK][16], keys_down[NTRK];   /* lat_bits: the notes latched (no arp); keys_down: keys physically down */
static uint32_t step_tick[NTRK];         /* the clock tick a track's pattern last stepped on */
static uint32_t seq_n[NTRK];             /* steps run since play started: pass = seq_n / length */
static int8_t drift_h[NTRK], drift_r[NTRK];   /* EUCL DRIFT: how far the hits and rotation have wandered */
static uint8_t prev_ok[NTRK];            /* the last tested hit played (for PRE) */
static uint32_t last_play[NTRK];         /* the clock tick of a track's last note, plus one */
static uint32_t was_playing;

/* a Euclidean pattern: step j (0..len-1) is a hit when (j * hits) mod len < hits; its hit number (j * hits) / len */
int32_t eu_hit(uint32_t j, uint32_t hits, uint32_t len)
{
    if (hits > len)
        hits = len;
    return (j * hits) % len < hits ? (int32_t)(j * hits / len) : -1;
}

/* does a hit's condition let it play on this pass? */
static uint32_t cond_ok(uint32_t t, uint32_t c, uint32_t pass)
{
    uint32_t nei = (t + NTRK - 1u) % NTRK;
    if (c >= C_1_2 && c <= C_4_4) {
        static const uint8_t AB[10][2] = {{0, 1}, {1, 2}, {2, 2}, {1, 3}, {2, 3}, {3, 3}, {1, 4}, {2, 4}, {3, 4}, {4, 4}};
        return pass % AB[c][1] == (uint32_t)AB[c][0] - 1u;
    }
    switch (c) {
    case C_FIRST: return pass == 0;
    case C_NFIRST: return pass != 0;
    case C_PRE: return prev_ok[t];
    case C_NPRE: return !prev_ok[t];
    case C_NEI: return last_play[nei] == clk_tick + (nei > t ? 0u : 1u);
    case C_NNEI: return last_play[nei] != clk_tick + (nei > t ? 0u : 1u);
    default: return 1;
    }
}

/* a sequenced note: it sounds, or with the arpeggio fed from the sequencer it goes into the arpeggio's list for its gate */
static void held_add(uint32_t t, uint32_t note, int32_t cents, uint32_t life);
static void seq_note(uint32_t t, int32_t note, int32_t cents, float vel, float gate_s, float tick_s)
{
    const uint8_t *p = sc.tp[t];
    last_play[t] = clk_tick + 1u;
    if (p[TP_ARPON] && p[TP_ARPSRC] != 0u) {
        uint32_t life = (uint32_t)(gate_s / tick_s + 0.999f);
        held_add(t, (uint32_t)note, cents, life < 1u ? 1u : life > 255u ? 255u : life);
        return;
    }
    voice_start_c(t, note, cents, vel, (int32_t)(gate_s * SR));
}

/* EUCL DRIFT, once a pass: the hits or the rotation wander by one, and now and then step back toward the set values */
static void eu_drift(uint32_t t, const uint8_t *p)
{
    if (am_rndf() >= pct(p[TP_EDRIFT]))
        return;
    if (am_rnd() & 1u) {
        int8_t d = drift_h[t];
        d = (int8_t)(d && (am_rnd() & 1u) ? (d > 0 ? d - 1 : d + 1) : d + (am_rnd() & 1u ? 1 : -1));
        drift_h[t] = d > 2 ? 2 : d < -2 ? -2 : d;
    } else {
        int8_t d = drift_r[t];
        d = (int8_t)(d && (am_rnd() & 1u) ? (d > 0 ? d - 1 : d + 1) : d + (am_rnd() & 1u ? 1 : -1));
        drift_r[t] = d > 3 ? 3 : d < -3 ? -3 : d;
    }
}

static void pat_step(uint32_t t, float tick_s, uint32_t rt, int32_t oct)
{
    const uint8_t *p = sc.tp[t];
    int32_t deg = -1;
    uint32_t len, k;
    float chance;
    step_tick[t] = clk_tick;
    seq_step_n[t]++;
    if (p[TP_SMODE] == 1u) {                 /* EUCLID */
        int32_t h, hits, rot, pos;
        len = p[TP_ELEN];
        k = seq_pos[t] % len;
        switch (p[TP_EDIR]) {
        case 0: pos = (int32_t)k; seq_pos[t] = (uint8_t)((k + 1u) % len); break;
        case 1: pos = (int32_t)(len - 1u - k); seq_pos[t] = (uint8_t)((k + 1u) % len); break;
        case 2:
            if (len > 1u && ((int32_t)k + seq_dir[t] < 0 || k + (uint32_t)seq_dir[t] >= len))
                seq_dir[t] = (int8_t)-seq_dir[t];
            pos = (int32_t)k;
            seq_pos[t] = (uint8_t)(len > 1u ? (int32_t)k + seq_dir[t] : 0);
            break;
        default: pos = (int32_t)(am_rnd() % len); seq_pos[t] = (uint8_t)((k + 1u) % len); break;
        }
        if (seq_n[t] % len == 0u && seq_n[t])
            eu_drift(t, p);
        hits = (int32_t)p[TP_EHITS] + drift_h[t];
        hits = hits < 0 ? 0 : hits > (int32_t)len ? (int32_t)len : hits;
        rot = (int32_t)(p[TP_EROT] % len) + drift_r[t];
        rot = ((rot % (int32_t)len) + (int32_t)len) % (int32_t)len;
        eu_hits_now[t] = (uint8_t)hits;
        eu_rot_now[t] = (uint8_t)rot;
        seq_cur[t] = (uint8_t)pos;
        h = eu_hit((uint32_t)(pos + (int32_t)len - rot) % len, (uint32_t)hits, len);
        if (h >= 0) {
            if (cond_ok(t, sc.cd[t][h], seq_n[t] / len)) {
                if (sc.hn[t][h] != REST)
                    deg = sc.hn[t][h];
                prev_ok[t] = 1;
            } else {
                prev_ok[t] = 0;
            }
        }
        seq_n[t]++;
        chance = pct(p[TP_ECHANCE]);
    } else {                                 /* STEP */
        len = p[TP_SLEN];
        k = seq_pos[t] % len;
        seq_cur[t] = (uint8_t)k;
        switch (p[TP_SDIR]) {
        case 0: seq_pos[t] = (uint8_t)((k + 1u) % len); break;
        case 1: seq_cur[t] = (uint8_t)(len - 1u - k); seq_pos[t] = (uint8_t)((k + 1u) % len); break;
        case 2:
            if (len > 1u && ((int32_t)k + seq_dir[t] < 0 || k + (uint32_t)seq_dir[t] >= len))
                seq_dir[t] = (int8_t)-seq_dir[t];
            seq_pos[t] = (uint8_t)(len > 1u ? (int32_t)k + seq_dir[t] : 0);
            break;
        default: seq_cur[t] = (uint8_t)(am_rnd() % len); seq_pos[t] = seq_cur[t]; break;
        }
        k = seq_cur[t];
        if (sc.son[t] >> k & 1u) {
            if (cond_ok(t, sc.cd[t][k], seq_n[t] / len)) {
                deg = sc.sn[t][k];
                prev_ok[t] = 1;
            } else {
                prev_ok[t] = 0;
            }
        }
        seq_n[t]++;
        if (deg >= 0) {
            if (am_rndf() < pct(p[TP_SMUT]) * 0.5f)        /* MUTATE: now and then another note of the scale */
                deg = (int32_t)(am_rnd() % 8u);
        }
        chance = pct(p[TP_SCHANCE]);
    }
    if (deg < 0 || !playing || am_rndf() >= chance * (0.6f + 0.8f * pct(sc.gp[GP_ACT])))
        return;
    {
        float gate = tick_s * (float)rt * (0.05f + 3.95f * pct(p[TP_GATE]) * pct(p[TP_GATE]));
        float vel = 1.0f - pct(p[TP_ACCENT]) * am_rndf() * 0.7f;
        seq_note(t, degree_note(deg, oct), degree_cents(deg, oct), vel, gate, tick_s);
    }
}

static void gen_step(uint32_t t, float tick_s)
{
    uint8_t *p = sc.tp[t];
    motif_t *m = &mo[t];
    uint32_t rt = RATE_TICKS[p[TP_RATE]], steps = p[TP_STEPS], len = SCALE_LEN[sc.gp[GP_SCALE]];
    int32_t deg, span, oct = INST_OCT[p[TP_INST]] + (int32_t)p[TP_OCT] - 3;
    float dens = pct(p[TP_DENS]) * (0.3f + 1.4f * pct(sc.gp[GP_ACT]));
    if (clk_tick % rt)
        return;
    if (p[TP_SMODE]) {
        pat_step(t, tick_s, rt, oct);
        return;
    }
    if (m->pos >= steps)
        m->pos = 0;
    span = 1 + (int32_t)(pct(p[TP_RANGE]) * (float)(len * 2u));
    if (!(m->have >> 0 & 1u) || am_rndf() >= pct(p[TP_DEJAVU])) {   /* deja vu: replay the motif, or write a new step */
        int32_t d = am_rndf() < dens ? (int32_t)(am_rnd() % (uint32_t)span) : -100;
        if (d != -100 && p[TP_INST] == I_DRONE && am_rndf() < 0.6f)
            d = (int32_t)(am_rnd() % 3u) * (int32_t)(len > 5u ? 2u : 1u) * 2 % span;   /* drones like roots and fifths */
        m->deg[m->pos] = (int8_t)d;
        if (m->pos + 1u >= steps)
            m->have = 1;
    }
    deg = m->deg[m->pos];
    m->pos++;
    if (deg == -100 || !playing)
        return;
    {
        float gate = tick_s * (float)rt * (0.05f + 3.95f * pct(p[TP_GATE]) * pct(p[TP_GATE]));
        float vel = 1.0f - pct(p[TP_ACCENT]) * am_rndf() * 0.7f;
        seq_note(t, degree_note(deg, oct), degree_cents(deg, oct), vel, gate, tick_s);
    }
}

static void arp_play(uint32_t t, float tick_s, uint32_t rt, uint32_t n);
static void held_remove(uint32_t t, uint32_t note, int32_t cents);
static void held_remove_at(uint32_t t, uint32_t i);
static void arp_step(uint32_t t, float tick_s)
{
    static const uint8_t AR[4] = {1, 2, 4, 8};
    uint8_t *p = sc.tp[t];
    uint32_t n = held_n[t], rt = AR[p[TP_ARPRATE]], i;
    if (!p[TP_ARPON]) {                              /* arpeggio off: forget the sequenced notes */
        held_n[t] = 0;
        return;
    }
    if (n && !(clk_tick % rt))
        arp_play(t, tick_s, rt, n);
    for (i = 0; i < held_n[t];)                      /* sequenced notes run out after their gate */
        if (hlife[t][i] && !--hlife[t][i]) {
            held_remove_at(t, i);
        } else {
            i++;
        }
}
static void arp_play(uint32_t t, float tick_s, uint32_t rt, uint32_t n)
{
    uint8_t *p = sc.tp[t];
    uint32_t k;
    switch (p[TP_ARPPAT]) {
    case 0: k = arp_i[t] % n; arp_i[t] = (uint8_t)((k + 1u) % n); break;
    case 1: k = (n - 1u) - arp_i[t] % n; arp_i[t] = (uint8_t)((arp_i[t] + 1u) % n); break;
    case 2:
        k = arp_i[t] % n;
        if (n > 1u) {
            if ((int32_t)k + arp_dir[t] < 0 || k + (uint32_t)arp_dir[t] >= n)
                arp_dir[t] = (int8_t)-arp_dir[t];
            arp_i[t] = (uint8_t)((int32_t)k + arp_dir[t]);
        }
        break;
    default: k = am_rnd() % n; break;
    }
    voice_start_c(t, held[t][k], hcent[t][k], 0.9f, (int32_t)(tick_s * (float)rt * (0.1f + 1.4f * pct(p[TP_ARPGATE])) * SR));
}

static void held_add(uint32_t t, uint32_t note, int32_t cents, uint32_t life)
{
    uint32_t i, j;
    for (i = 0; i < held_n[t]; i++)
        if (held[t][i] == note && hcent[t][i] == cents) {
            if (hlife[t][i] && life > hlife[t][i])    /* a sequenced note again: keep it longer; a held key stays held */
                hlife[t][i] = (uint8_t)life;
            else if (!life)
                hlife[t][i] = 0;
            return;
        }
    if (held_n[t] >= 8u)
        return;
    for (i = 0; i < held_n[t] && held[t][i] < note; i++)
        ;
    for (j = held_n[t]; j > i; j--)
        held[t][j] = held[t][j - 1], hlife[t][j] = hlife[t][j - 1], hcent[t][j] = hcent[t][j - 1];
    held[t][i] = (uint8_t)note;
    hcent[t][i] = (int8_t)cents;
    hlife[t][i] = (uint8_t)life;
    held_n[t]++;
}
static void held_remove_at(uint32_t t, uint32_t i)
{
    uint32_t j;
    for (j = i; j + 1u < held_n[t]; j++)
        held[t][j] = held[t][j + 1], hlife[t][j] = hlife[t][j + 1], hcent[t][j] = hcent[t][j + 1];
    held_n[t]--;
}

/* a key let go: the keyboard's entry of that note (not a sequenced one of the same pitch), the same cents if there are two */
static void held_remove(uint32_t t, uint32_t note, int32_t cents)
{
    uint32_t i, at = held_n[t];
    for (i = 0; i < held_n[t]; i++)
        if (held[t][i] == note && !hlife[t][i] && (at == held_n[t] || hcent[t][i] == cents))
            at = i;
    if (at < held_n[t])
        held_remove_at(t, at);
}


/* the arpeggio's list without the keys: only the sequencer's timed notes stay */
static void held_clear_keys(uint32_t t)
{
    uint32_t i = 0;
    while (i < held_n[t]) {
        if (!hlife[t][i])
            held_remove_at(t, i);
        else
            i++;
    }
}

/* REVENANT (tracks 1-3): the last 32 keys played live are remembered with their times and lengths (the clock's own ticks,
 * so bars line up). Now and then, on a bar, something is picked from the memory and replayed later as an echo: either a
 * short phrase (WINDOW low: 1 to 4 notes) or a whole window of 1 to 4 bars, silences included. Its timing is loosened
 * (LOOSE), some notes are moved within the scale (WARP), and each voice is aged (HAUNT: duller, wobblier, in engines.c).
 * All of it is at event rate: nothing per sample. */
#define RV_TRK 3u
#define RV_MEM 32u
#define RV_QN 16u
typedef struct { float t; uint8_t note, vel, len; int8_t cents; } rvev_t;
typedef struct { float due, haunt; uint8_t note, vel, len; int8_t cents; } rvq_t;
static rvev_t rv_ev[RV_TRK][RV_MEM];
static uint8_t rv_n[RV_TRK], rv_w[RV_TRK];
static rvq_t rv_q[RV_TRK][RV_QN];
static uint8_t rv_qn[RV_TRK];

static float clk_now(float tl)           /* the clock's position in ticks, between the ticks too */
{
    return (float)clk_tick - clk_left / tl;
}

static void rv_key(uint32_t t, const kev_t *e, float tl)
{
    uint32_t i;
    float now = clk_now(tl);
    if (t >= RV_TRK)
        return;
    if (e->on) {
        rvev_t *v = &rv_ev[t][rv_w[t]];
        v->t = now;
        v->note = e->note;
        v->cents = e->cents;
        v->vel = e->vel;
        v->len = 0;
        rv_w[t] = (uint8_t)((rv_w[t] + 1u) % RV_MEM);
        if (rv_n[t] < RV_MEM)
            rv_n[t]++;
    } else {
        for (i = 0; i < rv_n[t]; i++) {                  /* the latest note of this pitch still open: close it */
            rvev_t *v = &rv_ev[t][(rv_w[t] + 2u * RV_MEM - 1u - i) % RV_MEM];
            if (v->note == e->note && !v->len) {
                float d = now - v->t;
                v->len = (uint8_t)(d < 1.0f ? 1.0f : d > 255.0f ? 255.0f : d);
                break;
            }
        }
    }
}

/* the scale degree nearest a pitch (in cents), searched over about nine octaves */
static int32_t rv_degree(int32_t cents)
{
    int32_t d, best = 0, bd = 1 << 30;
    for (d = -14; d < 70; d++) {
        int32_t a = degree_note(d, 0) * 100 + degree_cents(d, 0) - cents;
        a = a < 0 ? -a : a;
        if (a < bd)
            bd = a, best = d;
    }
    return best;
}

/* queue one remembered note, rel ticks into the echo: loosened, maybe warped, aged */
static void rv_add(uint32_t t, const rvev_t *e, float base, float rel)
{
    const uint8_t *p = sc.tp[t];
    float loose = (float)p[TP_RVLOOSE], pw = pct(p[TP_RVWARP]);
    int32_t note = e->note, cents = e->cents, g, olen = SCALE_LEN[sc.gp[GP_SCALE]];
    rvq_t *q;
    if (loose < 25.0f) {                                  /* LOOSE low: snapped to the eighths */
        rel = (float)(2u * (uint32_t)(rel * 0.5f + 0.5f));
    } else {
        rel = (float)(uint32_t)(rel + 0.5f);              /* the sixteenths */
        if (loose >= 50.0f && (((uint32_t)base + (uint32_t)rel) & 1u))   /* swing: the offbeats late */
            rel += 0.33f * pct((uint32_t)(loose < 75.0f ? (loose - 50.0f) * 4.0f : 100.0f));
        if (loose >= 75.0f)                               /* free: drifting and stretched */
            rel = rel * (1.0f + 0.12f * am_rnds()) + 0.5f * am_rnds() * (loose - 75.0f) * 0.04f;
    }
    g = rv_degree(note * 100 + cents);                    /* always a note of the scale as it is now (the key may have drifted) */
    if (am_rndf() < pw) {                                 /* WARP: another note of the scale, now and then an octave away */
        static const int8_t MV[4] = {-2, -1, 1, 2};
        g += MV[am_rnd() & 3u];
        if (am_rndf() < pw * 0.15f)
            g += am_rnd() & 1u ? olen : -olen;
    }
    note = degree_note(g, 0);
    cents = degree_cents(g, 0);
    if (note < 12 || note > 115 || rv_qn[t] >= RV_QN)
        return;
    q = &rv_q[t][rv_qn[t]++];
    q->due = base + (rel < 0.0f ? 0.0f : rel);
    q->note = (uint8_t)note;
    q->cents = (int8_t)cents;
    q->vel = (uint8_t)(e->vel * (0.4f + 0.3f * am_rndf()));
    q->len = e->len ? e->len : 4u;
    q->haunt = pct(p[TP_RVHAUNT]) * (0.6f + 0.4f * am_rndf());
}

/* pick something from the memory and queue its notes. WINDOW 25 and up: a bar-aligned stretch of 1 to 4 bars of what was
 * played, rests and all, replayed from the next bar (plus LAG); below that, a short phrase of up to 4 notes after LAG */
static void rv_phrase(uint32_t t, float tl)
{
    const uint8_t *p = sc.tp[t];
    uint32_t n = rv_n[t], i, k = 0, s0;
    float now = clk_now(tl), lag = (float)(uint32_t)(pct(p[TP_RVLAG]) * 62.0f);
    if (!n || rv_qn[t])
        return;
    s0 = am_rnd() % n;
    if (p[TP_RVLEN] >= 25u) {
        uint32_t bars = 1u + (uint32_t)(p[TP_RVLEN] - 25u) / 19u;
        float ws = (float)((uint32_t)(rv_ev[t][(rv_w[t] + RV_MEM - n + s0) % RV_MEM].t / 16.0f) * 16u);
        float wend = ws + 16.0f * (float)(bars > 4u ? 4u : bars);
        float base = (float)((uint32_t)(now / 16.0f) * 16u + 16u) + lag;   /* the next bar, then LAG */
        for (i = 0; i < n; i++) {
            const rvev_t *e = &rv_ev[t][(rv_w[t] + RV_MEM - n + i) % RV_MEM];
            if (e->t >= ws && e->t < wend)
                rv_add(t, e, base, e->t - ws);
        }
    } else {
        uint32_t maxk = 1u + am_rnd() % 4u;
        float base = (float)(uint32_t)now + 1.0f + (float)(uint32_t)(2.0f + pct(p[TP_RVLAG]) * 62.0f), t0 = 0.0f, prev = 0.0f;
        for (i = s0; i < n && k < maxk; i++) {
            const rvev_t *e = &rv_ev[t][(rv_w[t] + RV_MEM - n + i) % RV_MEM];
            if (!k)
                t0 = prev = e->t;
            if (e->t - t0 > 48.0f || e->t - prev > 24.0f)
                break;
            prev = e->t;
            rv_add(t, e, base, e->t - t0);
            k++;
        }
    }
}

/* after the clock: the bar's chance of a haunting, and the queued notes that have come due */
static void rv_block(uint32_t n, float tl, uint32_t bar)
{
    uint32_t t, i;
    float now = clk_now(tl), ahead = now + (float)n / tl;   /* tl is the tick's length in samples */
    for (t = 0; t < RV_TRK; t++) {
        const uint8_t *p = sc.tp[t];
        if (!p[TP_RVAMT]) {
            rv_qn[t] = 0;
            continue;
        }
        if (bar && rv_qn[t] == 0u && am_rndf() < pct(p[TP_RVAMT]) * 0.6f)
            rv_phrase(t, tl);
        for (i = 0; i < rv_qn[t];) {
            rvq_t *q = &rv_q[t][i];
            if (q->due <= ahead) {
                float gate = (float)q->len * tl * (0.8f + 0.8f * am_rndf());
                voice_start_h(t, q->note, q->cents, (float)q->vel / 127.0f, (int32_t)gate, q->haunt);
                last_play[t] = clk_tick + 1u;
                *q = rv_q[t][--rv_qn[t]];
            } else {
                i++;
            }
        }
    }
}

/* LIVE REC: write a played key into the track's pattern at the nearest step (the one that played, or the next if more than
 * half its length has gone by), as the nearest scale degree of the track's octave range (octaves fold in) */
static void rec_key(uint32_t t, const kev_t *e, float tick_s)
{
    const uint8_t *p = sc.tp[t];
    uint32_t mode = p[TP_SMODE], len, dir, rt = RATE_TICKS[p[TP_RATE]], pos, d;
    int32_t oct = INST_OCT[p[TP_INST]] + (int32_t)p[TP_OCT] - 3, deg, best = 99999, want = 100 * (int32_t)e->note + e->cents;
    float el;
    if (!mode)
        return;
    for (d = 0, deg = 0; d < 16u; d++) {
        int32_t diff = degree_note((int32_t)d, oct) * 100 + degree_cents((int32_t)d, oct) - want, a = diff < 0 ? -diff : diff;
        int32_t fold = a % 1200;
        fold = fold > 600 ? 1200 - fold : fold;
        if (fold * 8 + a / 1200 < best)
            best = fold * 8 + a / 1200, deg = (int32_t)d;
    }
    len = mode == 1u ? p[TP_ELEN] : p[TP_SLEN];
    dir = mode == 1u ? p[TP_EDIR] : p[TP_SDIR];
    el = (float)(clk_tick - 1u - step_tick[t]) + 1.0f - clk_left / (tick_s * SR);
    pos = seq_cur[t] % len;
    if (el * 2.0f >= (float)rt && dir <= 1u)
        pos = dir ? len - 1u - seq_pos[t] % len : seq_pos[t] % len;
    if (mode == 2u) {
        sc.sn[t][pos] = (uint8_t)deg;
        sc.son[t] |= (uint16_t)(1u << pos);
    } else {
        uint32_t hits = eu_hits_now[t], rot = eu_rot_now[t] % len;
        int32_t h = -1;
        for (d = 0; d <= len / 2u && h < 0; d++) {
            h = eu_hit((pos + d + len - rot) % len, hits, len);
            if (h < 0)
                h = eu_hit((pos + len - d % len + len - rot) % len, hits, len);
        }
        if (h < 0)
            return;
        sc.hn[t][h] = (uint8_t)deg;
    }
    rec_dirty = 1;
}

static void key_play(const kev_t *e)
{
    uint32_t t = e->trk;
    rv_key(t, e, 15.0f / (float)sc.gp[GP_TEMPO] * SR);
    if (e->on && rec_mode == 1u && playing)
        rec_key(t, e, 15.0f / (float)sc.gp[GP_TEMPO]);
    if (sc.tp[t][TP_ARPON] && sc.tp[t][TP_ARPSRC] != 1u) {   /* with the arpeggio, keys only add notes to its list */
        if (e->on) {
            if (trk_latch[t] && !keys_down[t])      /* latched: the first key of a new chord drops the old one */
                held_clear_keys(t);
            if (keys_down[t] < 255u)
                keys_down[t]++;
            held_add(t, e->note, e->cents, 0u);
        } else {
            if (keys_down[t])
                keys_down[t]--;
            if (!trk_latch[t])                      /* latched: the notes stay when the keys go up */
                held_remove(t, e->note, e->cents);
        }
        return;
    }
    if (e->on) {
        uint8_t *lb = &lat_bits[t][e->note >> 3];
        if (trk_latch[t] && (*lb >> (e->note & 7u) & 1u)) {   /* latched and pressed again: let it go */
            *lb = (uint8_t)(*lb & ~(1u << (e->note & 7u)));
            voice_release_note(t, e->note);
            return;
        }
        voice_start_c(t, e->note, e->cents, (float)e->vel / 127.0f, -1);
        if (trk_latch[t])
            *lb = (uint8_t)(*lb | 1u << (e->note & 7u));
    } else if (!(lat_bits[t][e->note >> 3] >> (e->note & 7u) & 1u)) {
        voice_release_note(t, e->note);
    }
}

/* a track's latch turned off: everything it was holding goes */
static void latch_release(uint32_t t)
{
    uint32_t n;
    for (n = 0; n < 128u; n++)
        if (lat_bits[t][n >> 3] >> (n & 7u) & 1u)
            voice_release_note(t, (int32_t)n);
    for (n = 0; n < 16u; n++)
        lat_bits[t][n] = 0;
    held_clear_keys(t);
}

/* the key changed from outside (SEL and the keys, later a SEL sequencer): at the next bar if it is playing, at once if not */
volatile int8_t key_req = -1;
volatile uint8_t key_req_now;
void key_request(uint32_t key, uint32_t now)
{
    key_req_now = (uint8_t)now;
    key_req = (int8_t)(key % 12u);
}
static uint32_t key_apply(uint32_t bar)
{
    int32_t k = key_req;
    if (k < 0 || (!bar && playing && !key_req_now))
        return 0;
    sc.gp[GP_KEY] = (uint8_t)k;
    key_req = -1;
    return 1;
}

static void drift_bar(void)
{
    static const int8_t STEP[4] = {7, 5, 2, 0};
    int32_t k = sc.gp[GP_KEY], s;
    if (!playing || am_rndf() >= pct(sc.gp[GP_DRIFT]) * 0.12f)
        return;
    s = STEP[sc.gp[GP_MOVE]];
    if (s == 0)
        s = 1 + (int32_t)(am_rnd() % 11u);
    else if (am_rnd() & 1u)
        s = -s;
    sc.gp[GP_KEY] = (uint8_t)((k + s + 12) % 12);
    drift_count++;
}


/* once a block, before the voices: the queued keys and the MIDI in, then the clock's steps that fall in this block */
void seq_block(uint32_t n)
{
    uint32_t t, bar_tick;
    float tick_s = 15.0f / (float)sc.gp[GP_TEMPO];
    for (t = 0; t < NTRK; t++) {                   /* a latch turned off lets its notes go */
        if (lat_prev[t] && !trk_latch[t])
            latch_release(t);
        lat_prev[t] = trk_latch[t];
    }
    /* the keys and MIDI in */
    while (kq_r != kq_w) {
        key_play(&kq[kq_r & 31u]);
        kq_r = kq_r + 1u;
    }
    {
        uint32_t pkt;
        int port;
        while (plat_midi_in(&pkt, &port)) {
            uint32_t st = (pkt >> 8) & 0xF0u, ch = (pkt >> 8) & 0x0Fu, d1 = (pkt >> 16) & 0x7Fu, d2 = pkt >> 24;
            kev_t e;
            if (ch >= NTRK)
                ch = cur_trk;
            e.trk = (uint8_t)ch;
            e.note = (uint8_t)d1;
            e.vel = (uint8_t)d2;
            e.cents = 0;
            if (st == 0x90u && d2) {
                e.on = 1;
                key_play(&e);
            } else if (st == 0x80u || st == 0x90u) {
                e.on = 0;
                key_play(&e);
            }
        }
    }
    if (playing && !was_playing) {                 /* play starts: every pattern from its first step, FIRST passes again */
        for (t = 0; t < NTRK; t++) {
            seq_pos[t] = 0;
            seq_n[t] = 0;
            drift_h[t] = drift_r[t] = 0;
            prev_ok[t] = 1;
            seq_dir[t] = 1;
        }
    }
    was_playing = playing;
    bar_tick = 0;
    key_apply(0u);                                 /* a key asked for while stopped, or to change at once */
    /* the clock: sixteenths, swung */
    clk_left -= (float)n;
    while (clk_left <= 0.0f) {
        float sw = pct(sc.gp[GP_SWING]) * 0.33f;
        for (t = 0; t < NTRK; t++) {
            gen_step(t, tick_s);
            arp_step(t, tick_s);
        }
        if (clk_tick % 16u == 0u) {
            if (!key_apply(1u))
                drift_bar();
            bar_tick = 1;
        }
        clk_left += tick_s * SR * (clk_tick & 1u ? 1.0f - sw : 1.0f + sw);
        clk_tick++;
    }
    rv_block(n, tick_s * SR, bar_tick);
}

/* all notes off: the arpeggio's held keys forgotten */
void seq_panic(void)
{
    uint32_t k;
    for (k = 0; k < NTRK; k++) {
        uint32_t j;
        held_n[k] = 0;
        keys_down[k] = 0;
        for (j = 0; j < 16u; j++)
            lat_bits[k][j] = 0;
    }
    for (k = 0; k < RV_TRK; k++)
        rv_qn[k] = 0;
}
