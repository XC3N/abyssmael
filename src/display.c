/* SPDX-License-Identifier: MPL-2.0 */
/* DISPLAY: what the screen shows: the header, the pages' four values, HOME, MIX, the pattern view, the black-key map.
 * It reads the scene and the UI's state and draws with fm1-base's gfx.c (cv_*). Part of app.c's unity build. */
/* ---- the bell's pages (EDIT 1 to 3, ENV 1 and 2): the palette of the new look and one graphic per page ----
 * #006466 #065a60 #0b525b #144552 #1b3a4b #212f45 #272640 #312244 #3e1f47 #4d194d, and #041b15 #136f63 #22aaa1 #4ce0d2 */
#define PAL0 RGB(0, 100, 102)
#define PAL2 RGB(11, 82, 91)
#define PAL3 RGB(20, 69, 82)
#define PAL4 RGB(27, 58, 75)
#define PAL5 RGB(33, 47, 69)
#define PAL6 RGB(39, 38, 64)
#define PAL8 RGB(62, 31, 71)
#define PAL9 RGB(77, 25, 77)
/* the ground of the pictures: much darker than the palette's indigo, because the panel lifts dark colours a long way (a photo of
 * PAL6 to PAL4 on the device showed a pale blue) */
#define GND_A RGB(3, 3, 10)
#define GND_B RGB(2, 9, 14)
#define ACC1 RGB(19, 111, 99)
#define ACC2 RGB(34, 170, 161)
#define ACC3 RGB(76, 224, 210)
static const int8_t SIN96[96] = {100,100,99,98,97,95,92,90,87,83,79,75,71,66,61,56,50,44,38,32,26,20,13,7,0,-7,-13,-20,
    -26,-32,-38,-44,-50,-56,-61,-66,-71,-75,-79,-83,-87,-90,-92,-95,-97,-98,-99,-100,-100,-100,-99,-98,-97,-95,
    -92,-90,-87,-83,-79,-75,-71,-66,-61,-56,-50,-44,-38,-32,-26,-20,-13,-7,0,7,13,20,26,32,38,44,50,56,61,66,
    71,75,79,83,87,90,92,95,97,98,99,100};   /* (cos of step i/96 of a turn: sin is the same table a quarter turn on) */
/* EUCL ring: hit h of n runs plum, teal, bright teal, so the hits can be told apart while the pattern rotates */
static uint16_t hit_colour(uint32_t h, uint32_t n)
{
    static const uint8_t G[3][3] = {{77, 25, 77}, {19, 111, 99}, {76, 224, 210}};
    uint32_t pos = n > 1u ? h * 200u / (n - 1u) : 0u;   /* 0..200 */
    uint32_t i = pos >= 100u ? 1u : 0u, f = pos - i * 100u, c[3], j;
    for (j = 0; j < 3u; j++)
        c[j] = ((uint32_t)G[i][j] * (100u - f) + (uint32_t)G[i + 1u][j] * f) / 100u;
    return RGB(c[0], c[1], c[2]);
}

static uint32_t seq_head_cur(void)       /* the step the sequencer is on, as the pattern page shows it */
{
    const uint8_t *p = sc.tp[cur_trk];
    uint32_t mode = p[TP_SMODE], len = mode == 1u ? p[TP_ELEN] : mode == 2u ? p[TP_SLEN] : p[TP_STEPS];
    return mode ? seq_cur[cur_trk] : (mo[cur_trk].pos + len - 1u) % len;
}
static uint32_t seq_drawn = 0xFFu;      /* the step the last frame showed */
static uint32_t seq_head_moved(void)     /* the step changed since the last frame: draw now, not on the next 100 ms tick */
{
    return ui.page == PG_SEQ && playing && seq_head_cur() != seq_drawn;
}
static uint32_t pic_moves(void)         /* the pictures that move by themselves: the bell METAL, and the warp-field ones */
{
    uint32_t inst = sc.tp[cur_trk][TP_INST];
    if (ui.page == PG_HOME && ui.sub[PG_HOME] == 0u)   /* the HOME scene moves with what plays */
        return 1;
    if (ui.seq_hold)                                   /* SEQ held: the erase progress */
        return 1;
    if (ui.page == PG_SEQ)                             /* the pattern's playhead: redrawn when the step changes (see seq_head_moved) */
        return 0;
    if (ui.page != PG_EDIT)
        return 0;
    return ui.sub[PG_EDIT] == 0u && inst == I_BELL ? 1u : (inst == I_TEXTURE && ui.sub[PG_EDIT] < 2u) || (inst == I_DRONE && ui.sub[PG_EDIT] == 1u);
}
static uint32_t bell_page(uint32_t pg)
{
    return pg == PG_EDIT || pg == PG_ENV || pg == PG_LFO;
}
static void bell_dot(int32_t cx, int32_t cy, int32_t r, uint32_t a, uint16_t c)   /* a point on a circle, a in 0..95 */
{
    cv_rect(cx + r * SIN96[a % 96u] / 100 - 1, cy - r * SIN96[(a + 72u) % 96u] / 100 - 1, 2, 2, c);
}
static uint16_t mixc(uint16_t a, uint16_t b, uint32_t f)   /* a to b, f 0..100 (a rough blend of the two 565 colours) */
{
    uint32_t ar = a >> 11, ag = (a >> 5) & 63u, ab = a & 31u, br = b >> 11, bg = (b >> 5) & 63u, bb = b & 31u;
    return (uint16_t)(((ar * (100u - f) + br * f) / 100u) << 11 | ((ag * (100u - f) + bg * f) / 100u) << 5 | ((ab * (100u - f) + bb * f) / 100u));
}
/* a curve as columns: heights from f(x) in 0..h; the fill fades from the edge to the base */
static void bell_graph(const uint8_t *pt, int32_t y0, int32_t h, uint16_t top, uint16_t bot)   /* pt: 232 heights, 0..h */
{
    int32_t x;
    for (x = 0; x < 232; x++) {
        int32_t v = pt[x], y;
        if (v <= 0)
            continue;
        for (y = 0; y < v; y += 2)
            cv_rect(4 + x, y0 - y, 1, 2, mixc(bot, top, (uint32_t)(y * 100 / (h ? h : 1))));
        cv_rect(4 + x, y0 - v, 1, 2, ACC3);
    }
}
/* the envelope's curve of attack, decay, sustain and release (0..100 each) over 232 columns, height h */
static void env_curve(uint8_t *pt, uint32_t a, uint32_t dc, uint32_t s, uint32_t r, int32_t h)
{
    int32_t wa = 6 + (int32_t)a * 60 / 100, wd = 6 + (int32_t)dc * 60 / 100, ws = 40, wr = 6 + (int32_t)r * 60 / 100, x;
    int32_t tot = wa + wd + ws + wr, sh = (int32_t)s * h / 100;
    for (x = 0; x < 232; x++) {
        int32_t u = x * tot / 232, v;
        if (u < wa)
            v = h * u / wa;
        else if (u < wa + wd)
            v = h - (h - sh) * (u - wa) / wd;
        else if (u < wa + wd + ws)
            v = sh;
        else
            v = sh * (tot - u) / wr;
        pt[x] = (uint8_t)(v < 0 ? 0 : v);
    }
}
/* METAL, drawn per pixel: the distance of each pixel to the centre goes through a table, then two per-frame tables (the rings
 * and the glow, by distance) give an intensity that is added to a ground that fades from indigo down. The beat splits it
 * into two centres that circle slowly; the rings drift outward and brighten when the bell is struck. */
static uint8_t d3_tab[4097];                 /* 3 x the distance (in pixels), for a squared distance 0..4096 */
static uint8_t d3_ready, bell_ring, bell_last;
static uint32_t bell_t0;                /* when the bell was last struck: the picture moves from that moment, not with the clock */
/* a value in the big type, in the smaller one when it would run into the next column (FREE, 1/8., names) */
static void big_value(int32_t cx, const char *t)   /* centred on cx, the biggest font that fits a 56 px segment */
{
    if (text_w(&FONT_L, t) > 56 && text_w(&FONT_M, t) > 56 && text_w(&FONT_S, t) > 56)
        cv_text(cx - text_w(&FONT_XS, t) / 2, 130, &FONT_XS, t, C_WHITE);
    else if (text_w(&FONT_L, t) > 56 && text_w(&FONT_M, t) > 56)
        cv_text(cx - text_w(&FONT_S, t) / 2, 128, &FONT_S, t, C_WHITE);
    else if (text_w(&FONT_L, t) > 56)
        cv_text(cx - text_w(&FONT_M, t) / 2, 124, &FONT_M, t, C_WHITE);
    else
        cv_text(cx - text_w(&FONT_L, t) / 2, 120, &FONT_L, t, C_WHITE);
}
static void knob_stripe(void) {}   /* the segments are only a layout: four equal 60 px, nothing drawn */
static void d3_init(void)
{
    uint32_t r = 0, i;
    if (d3_ready)
        return;
    for (i = 0; i <= 4096u; i++) {           /* once: 3 x sqrt(d2) by counting */
        while ((r + 1u) * (r + 1u) <= i * 9u)
            r++;
        d3_tab[i] = (uint8_t)r;
    }
    d3_ready = 1;
}
static uint32_t clip_y = 162u;              /* the picture's bottom edge while one is drawn (the values sit below it): light is cut off here */
/* add light to a pixel: i 0..255 of the colour (r 0..31, g 0..63, b 0..31 at full) */
static void light_px(int32_t x, int32_t y, uint32_t i, uint32_t cr, uint32_t cg, uint32_t cb)
{
    uint16_t v;
    uint32_t r, g, b;
    if ((uint32_t)x >= cv_w || (uint32_t)y >= clip_y)
        return;
    v = swap16(cv_px[(uint32_t)y * cv_w + (uint32_t)x]);
    r = (uint32_t)(v >> 11) + (cr * i >> 8);
    g = (uint32_t)((v >> 5) & 63u) + (cg * i >> 8);
    b = (uint32_t)(v & 31u) + (cb * i >> 8);
    cv_px[(uint32_t)y * cv_w + (uint32_t)x] = swap16((uint16_t)((r > 31u ? 31u : r) << 11 | (g > 63u ? 63u : g) << 5 | (b > 31u ? 31u : b)));
}
/* one row of the ground, dithered: the blend is worked out in 8 bits per channel and a 4x4 Bayer pattern decides each pixel's
 * rounding to 565, so the few dark levels the panel has don't show as bands. f is 0..100 from GND_A to GND_B */
static void ground_row(int32_t gy, uint32_t f)
{
    static const int8_t BY[16] = {-8, 0, -6, 2, 4, -4, 6, -2, -5, 3, -7, 1, 7, -1, 5, -3};
    int32_t x;
    int32_t r = 3 + (2 - 3) * (int32_t)f / 100, g = 3 + (9 - 3) * (int32_t)f / 100, b = 10 + (14 - 10) * (int32_t)f / 100;
    for (x = 0; x < 240; x++) {
        int32_t d = BY[(gy & 3) * 4 + (x & 3)], rr = (r + d) >> 3, gg = (g + d) >> 2, bb = (b + d) >> 3;
        rr = rr < 0 ? 0 : rr > 31 ? 31 : rr; gg = gg < 0 ? 0 : gg > 63 ? 63 : gg; bb = bb < 0 ? 0 : bb > 31 ? 31 : bb;
        cv_px[(uint32_t)gy * cv_w + (uint32_t)x] = swap16((uint16_t)(rr << 11 | gg << 5 | bb));
    }
}
/* a soft glow of radius rad (<= 12) around a point, in a 565 colour, amount 0..255 */
static void glow_at(int32_t cx, int32_t cy, int32_t rad, uint16_t col, uint32_t amt)
{
    int32_t x, y;
    uint32_t cr = col >> 11, cg = (col >> 5) & 63u, cb = col & 31u, r2 = (uint32_t)(rad * rad);
    int32_t y0 = -rad > -cy ? -rad : -cy, y1 = rad < (int32_t)clip_y - 1 - cy ? rad : (int32_t)clip_y - 1 - cy;
    for (y = y0; y <= y1; y++)
        for (x = -rad; x <= rad; x++) {
            uint32_t d2 = (uint32_t)(x * x + y * y);
            if (d2 < r2) {
                static const int8_t BY[16] = {-6, 2, -4, 4, 6, -2, 8, 0, -3, 5, -5, 3, 9, 1, 7, -1};   /* 4x4 Bayer: no banding in the fall-off */
                uint32_t q = (r2 - d2) * 255u / r2, l = q * q / 255u * amt / 255u;
                int32_t dl = (int32_t)l + (l ? BY[((cy + y) & 3) * 4 + ((cx + x) & 3)] : 0);
                light_px(cx + x, cy + y, dl < 0 ? 0u : (uint32_t)dl, cr, cg, cb);
            }
        }
}
static void disc_at(int32_t cx, int32_t cy, int32_t rad, uint16_t col)
{
    int32_t x, y;
    for (y = -rad; y <= rad; y++)
        for (x = -rad; x <= rad; x++)
            if (x * x + y * y <= rad * rad + rad / 2)
                cv_pset(cx + x, cy + y, col);
}
static void ed_sky(int32_t hz, uint32_t haze);
static void bell_metal(const uint8_t *p)
{
    uint32_t ratio = p[TP_P0], idx = p[TP_P1], dec = p[TP_P2], beat = p[TP_P3];
    uint32_t now = plat_ms(), act = trk_active[cur_trk], n = 3u + idx * 8u / 100u, gap3 = 3u * (5u + ratio * 8u / 100u), i, y, x, t, drift3, en;
    uint8_t lut[256];
    int32_t cxa, cya, cxb, cyb, sep, two = beat >= 4u;
    d3_init();
    if (act > bell_last) {                    /* a note began on this track: the bell is struck */
        bell_ring = 255;
        bell_t0 = now;
    }
    t = now - bell_t0;                        /* ms since the strike: the rings spread out once and fade, then the picture rests */
    if (t > 12000u)
        t = 12000u;
    drift3 = (t * (6u + ratio * 12u / 100u) / 1000u) % gap3;
    bell_last = (uint8_t)act;
    bell_ring = (uint8_t)(bell_ring - (uint32_t)bell_ring * (4u + dec * 16u / 100u) / 256u);
    en = 64u + (uint32_t)bell_ring * 191u / 255u;       /* the rings' energy 64..255 */
    for (i = 0; i < 256u; i++) {              /* intensity by 3 x distance: the rings, then the glow */
        uint32_t v = 0, g, ri, w, hw3, f, th;
        int32_t xx = (int32_t)i - 18 - (int32_t)drift3;
        if (xx >= 0) {
            ri = (uint32_t)xx / gap3;
            w = (uint32_t)xx % gap3;
            if (ri < n) {
                th = 6u + (n - ri) * 16u / n;                           /* thickness in tenths of a pixel */
                hw3 = th * 3u / 20u + 1u;
                w = w > gap3 / 2u ? w - gap3 / 2u : gap3 / 2u - w;      /* distance from the ring's middle line, in 3x pixels */
                v = w >= hw3 ? 0u : 255u - w * 255u / hw3;
                f = (n + 1u - ri) * 255u / (n + 1u);
                if (dec > 33u)
                    f = f * f / 255u;
                if (dec > 66u)
                    f = f * f / 255u;
                v = v * f / 255u * en / 255u;
            }
        }
        g = i >= 162u ? 0u : (162u - i) * 255u / 162u;                 /* the glow: a soft disc, 0.3 at the middle */
        g = g * g / 255u * (60u + (uint32_t)bell_ring * 80u / 255u) / 255u;
        lut[i] = (uint8_t)(v + g > 255u ? 255u : v + g);
    }
    sep = (int32_t)beat * 14 / 100 * (int32_t)bell_ring / 255;   /* the two bells part while it rings, and come together as it fades */
    cxa = 120 - sep * two;                    /* detune: the two bells part sideways only */
    cya = 50;
    cxb = 120 + sep * two;
    cyb = 50;
    ed_sky(70, 0);                            /* the scene's sky and water; the rings spread over it from the moon */
    for (y = 0; y < 100u; y++) {
        for (x = 42; x < 198u; x++) {
            int32_t ax = (int32_t)x - cxa, ay = (int32_t)y - cya;
            uint32_t da = (uint32_t)(ax * ax + ay * ay), db = 0xFFFFu, ia = 0, ib = 0, r, g, b, gv = swap16(cv_px[y * cv_w + x]), gr = gv >> 11, gg = (gv >> 5) & 63u, gb = gv & 31u;
            if (da <= 4096u)
                ia = lut[d3_tab[da]];
            if (two) {
                int32_t bx = (int32_t)x - cxb, by = (int32_t)y - cyb;
                db = (uint32_t)(bx * bx + by * by);
                if (db <= 4096u)
                    ib = lut[d3_tab[db]];
            }
            if (!(ia | ib))
                continue;
            r = gr + ((9u * ia + 4u * ib) >> 8);
            g = gg + ((56u * ia + 42u * ib) >> 8);
            b = gb + ((26u * ia + 20u * ib) >> 8);
            cv_px[y * cv_w + x] = swap16((uint16_t)((r > 31u ? 31u : r) << 11 | (g > 63u ? 63u : g) << 5 | (b > 31u ? 31u : b)));
        }
    }
    disc_at(cxa, cya, 11, RGB(201, 243, 238));      /* the moon (two, parted, with the beat) and its light on the water */
    if (two)
        disc_at(cxb, cyb, 11, RGB(201, 243, 238));
    for (i = 0; i < 4u; i++) {
        int32_t wy = 74 + (int32_t)i * 6;
        cv_rect(cxa - 12 + (int32_t)i * 3, wy, 24 - (int32_t)i * 6, 1, mixc(PAL2, RGB(201, 243, 238), 60u - i * 14u));
        if (two)
            cv_rect(cxb - 12 + (int32_t)i * 3, wy, 24 - (int32_t)i * 6, 1, mixc(PAL2, RGB(201, 243, 238), 60u - i * 14u));
    }
}

/* a curve given as heights in sixteenths of a pixel for n columns: smooth (each point split over two pixels), the steep parts joined,
 * with a soft bloom either side */
static void soft_plot(int32_t x, int32_t y16, uint32_t k, uint32_t cr, uint32_t cg, uint32_t cb);
static void wave_draw(const int32_t *y16, uint32_t n)
{
    uint32_t x;
    for (x = 0; x < n; x++) {
        int32_t y = y16[x], lo = y, hi = y, yy;
        if (x) {
            int32_t pv = y16[x - 1];
            lo = pv < y ? pv : y;
            hi = pv < y ? y : pv;
        }
        for (yy = lo; yy < hi - 16; yy += 16)            /* a steep stretch: fill it in */
            soft_plot(4 + (int32_t)x, yy + 16, 180u, 9, 56, 26);
        soft_plot(4 + (int32_t)x, y, 255u, 9, 56, 26);
        soft_plot(4 + (int32_t)x, y - 32, 80u, 5, 36, 20);
        soft_plot(4 + (int32_t)x, y + 32, 80u, 5, 36, 20);
    }
}
/* ---- the other instruments' EDIT 1 and 2: one picture each, from the four values (the bell's are in bell_draw) ---- */
static int32_t sin96(uint32_t i) { return SIN96[(i + 72u) % 96u]; }
static int32_t cos96(uint32_t i) { return SIN96[i % 96u]; }
/* a point at (x16, y16)/16 splatted over four pixels (bilinear), added as light: the building block of smooth rings */
static void splat(int32_t x16, int32_t y16, uint32_t k, uint32_t cr, uint32_t cg, uint32_t cb)
{
    int32_t x = x16 >> 4, y = y16 >> 4, fx = x16 & 15, fy = y16 & 15;
    light_px(x, y, k * (uint32_t)((16 - fx) * (16 - fy)) >> 8, cr, cg, cb);
    light_px(x + 1, y, k * (uint32_t)(fx * (16 - fy)) >> 8, cr, cg, cb);
    light_px(x, y + 1, k * (uint32_t)((16 - fx) * fy) >> 8, cr, cg, cb);
    light_px(x + 1, y + 1, k * (uint32_t)(fx * fy) >> 8, cr, cg, cb);
}
/* an ellipse drawn smooth: sub-pixel points close enough to join, splatted over four pixels each; wob: a ripple 0..100.
 * c is a 565 colour, taken as the light to add. */
static void dot_ring(int32_t cx, int32_t cy, int32_t rx, int32_t ry, uint16_t c, uint32_t wob)
{
    uint32_t a, n = 96u + (uint32_t)(rx > ry ? rx : ry) * 3u, cr = c >> 11, cg = (c >> 5) & 63u, cb = c & 31u;
    for (a = 0; a < n; a++) {
        float th = (float)a * 6.2831853f / (float)n, w = wob ? fm_sinf(th * 6.0f) * (float)wob * 0.05f : 0.0f;
        splat((int32_t)(((float)cx + ((float)rx + w) * fm_sinf(th)) * 16.0f), (int32_t)(((float)cy - ((float)ry + w) * fm_sinf(th + 1.5707963f)) * 16.0f), 150u, cr, cg, cb);
    }
}
static void string_line(const uint32_t *h, int32_t cy, int32_t amp, uint32_t nh, uint32_t pos, uint32_t damp, uint16_t col)
{
    int32_t x, py = cy, px = 4;
    for (x = 0; x < 232; x++) {
        int32_t sum = 0, y;
        uint32_t m;
        for (m = 1; m <= nh; m++) {
            int32_t pk = sin96((m * (uint32_t)(pos * 48u / 100u + 1u) * 2u) % 96u) * 100 / 100;   /* the pluck point's weight on this harmonic */
            sum += sin96((m * 48u * (uint32_t)x / 232u) % 96u) * (pk < 0 ? -pk : pk) / (int32_t)m / 100;
        }
        y = cy - sum * amp / 100 * (100 - (int32_t)damp * 85 / 100 * x / 232) / 100;
        if (x)
            cv_line(px, py, 4 + x, y, col);
        px = 4 + x;
        py = y;
    }
    (void)h;
}
/* ---- the EDIT pictures are the HOME scene's elements, close up: pluck the stars, pad the purple haze, drone the glow in the deep,
 * texture the wind on the water; the bell's moon is in bell_metal. They flare when a note starts on the track. ---- */
static void row8(int32_t gy, int32_t r, int32_t g, int32_t b);
static uint32_t ed_a, ed_last, ed_t0;
static uint32_t ed_act(void)                 /* 0..255: a note began on this track, fading; a held voice keeps it up */
{
    uint32_t now = plat_ms(), dt = now - ed_t0, n = trk_active[cur_trk], d;
    if (dt > 200u)
        dt = 200u;
    ed_t0 = now;
    if (n > ed_last) {
        ed_a = 255u;
    } else {
        d = dt * (4u + ed_a / 24u) / 32u;
        ed_a = ed_a > d ? ed_a - d : 0u;
        if (n && ed_a < 120u)
            ed_a = 120u;
    }
    ed_last = n;
    return ed_a;
}
static void ed_sky(int32_t hz, uint32_t haze)    /* the scene's sky (haze 0..255 more purple) over its water, 100 rows */
{
    int32_t y;
    for (y = 0; y < 100; y++) {
        int32_t r, g, b, t8;
        if (y < hz) {
            int32_t pf;
            t8 = y * 255 / hz;
            r = 12 + 8 * t8 / 255; g = 10 + 47 * t8 / 255; b = 34 + 40 * t8 / 255;
            pf = (40 + (int32_t)haze * 130 / 255) * (255 - t8) / 255;
            r += (77 - r) * pf / 255; g += (25 - g) * pf / 255; b += (77 - b) * pf / 255;
            row8(y, r, g, b);
        } else if (y == hz) {
            row8(y, 34, 170, 161);
        } else {
            t8 = (y - hz) * 255 / (100 - hz);
            row8(y, 11 - 7 * t8 / 255, 82 - 55 * t8 / 255, 91 - 70 * t8 / 255);
        }
    }
}
static void ed_star(int32_t x, int32_t y, uint32_t k)
{
    light_px(x, y, k, 24, 48, 24);
    if (k > 150u) {
        light_px(x - 1, y, k / 3u, 24, 48, 24);
        light_px(x + 1, y, k / 3u, 24, 48, 24);
        light_px(x, y - 1, k / 3u, 24, 48, 24);
        light_px(x, y + 1, k / 3u, 24, 48, 24);
    }
}
static void inst_pic(const uint8_t *p, uint32_t sub)
{
    uint32_t inst = p[TP_INST], a = p[TP_P0 + sub * 4u], b = p[TP_P1 + sub * 4u], c = p[TP_P2 + sub * 4u], e = p[TP_P3 + sub * 4u], i, q;
    uint32_t now = plat_ms(), act = ed_act();
    int32_t x, y;
    if (inst == I_PLUCK && sub == 0u) {      /* STRING: damp, bright, sustain, position: stars; the pluck point is brightest, sustain reaches further, damp dims the far side */
        int32_t px = 12 + (int32_t)e * 216 / 100;
        uint32_t sd = 4242u;
        ed_sky(82, 0);
        for (q = 0; q < 46u; q++) {
            int32_t sx, sy, dist, reach = 50 + (int32_t)c * 2, lev;
            uint32_t tw;
            sd = sd * 1103515245u + 12345u; sx = 3 + (int32_t)((sd >> 8) % 234u);
            sd = sd * 1103515245u + 12345u; sy = 3 + (int32_t)((sd >> 8) % 72u);
            dist = sx > px ? sx - px : px - sx;
            if (sx > px)
                dist = dist * (100 + (int32_t)a * 2) / 100;
            lev = dist >= reach ? 0 : 255 * (reach - dist) / reach;
            tw = (uint32_t)(110 + SIN96[((now >> 5) * (1u + q % 3u) + q * 11u) % 96u]);
            ed_star(sx, sy, (uint32_t)((70 + lev * (40 + (int32_t)b) / 100 + (int32_t)act * lev / 600)) * tw / 210u);
        }
        glow_at(px, 40, 10 + (int32_t)b / 10, ACC3, 80u + act / 2u);
        disc_at(px, 40, 2, C_WHITE);
    } else if (inst == I_PLUCK) {            /* BOW: bow, octave, spread, drift: three constellations (the Dipper, Cassiopeia, the Cross): octave lights more of each, bow brightens the stars and
                                              * their faint links, spread parts them, drift sways them */
        static const int8_t CN[3][7][2] = {{{0, 6}, {10, 9}, {19, 6}, {28, 11}, {30, 22}, {44, 25}, {42, 36}},      /* the Dipper */
                                           {{0, 4}, {10, 24}, {20, 10}, {31, 26}, {42, 6}, {42, 6}, {42, 6}},      /* Cassiopeia (a W) */
                                           {{20, 0}, {20, 14}, {20, 28}, {20, 40}, {4, 14}, {36, 14}, {36, 14}}};  /* the Cross */
        static const uint8_t CL[3] = {7, 5, 6};
        int32_t s, k;
        ed_sky(82, 0);
        for (s = 0; s < 3; s++) {
            int32_t ox = 120 + (s - 1) * (62 + (int32_t)c * 22 / 100) - 22 + SIN96[((now >> 7) + (uint32_t)s * 31u) % 96u] * (int32_t)e / 1600,
                    oy = 12 + (s == 1 ? 28 : s == 2 ? 8 : 16) + (int32_t)c * (s - 1) / 20, n = 3 + (int32_t)b * ((int32_t)CL[s] - 3) / 100;
            for (k = 0; k < n; k++) {
                int32_t sx = ox + CN[s][k][0], sy = oy + CN[s][k][1];
                if (k && !(s == 2 && k >= 4))
                    cv_line(ox + CN[s][k - 1][0], oy + CN[s][k - 1][1], sx, sy, mixc(GND_A, PAL3, 25u + a * 60u / 100u));
                else if (s == 2 && k >= 4)
                    cv_line(ox + CN[s][1][0], oy + CN[s][1][1], sx, sy, mixc(GND_A, PAL3, 25u + a * 60u / 100u));
            }
            for (k = 0; k < n; k++) {
                int32_t sx = ox + CN[s][k][0], sy = oy + CN[s][k][1];
                glow_at(sx, sy, 5, ACC3, 40u + a / 2u + act / 4u);
                ed_star(sx, sy, 200u + a / 3u + act / 4u);
            }
        }
    } else if (inst == I_PAD && sub == 0u) { /* CHOIR: detune, voices, shape, chorus: haze clouds, scattered by the detune, softer with the shape, a wider halo with chorus */
        uint32_t n = 2u + b * 9u / 100u;
        ed_sky(82, 60u + act / 2u);
        for (i = 0; i < n; i++) {
            int32_t vx = 20 + (int32_t)i * 200 / (int32_t)(n - 1u), vy = 44 + ((int32_t)((i * 37u) % 11u) - 5) * (int32_t)a * 7 / 500;
            glow_at(vx, vy, 16 + (int32_t)c / 6 + (int32_t)e / 8, PAL9, 200u + e / 2u + act / 3u);
            glow_at(vx, vy, 8 + (int32_t)c / 10, PAL8, 230u);
        }
    } else if (inst == I_PAD) {              /* BLOOM: harmonic, vibrato, air, width: bands of haze, rippled by the vibrato, wider with the width, brighter with the air */
        uint32_t n = 2u + a * 6u / 100u;
        ed_sky(82, 100u + c + act / 3u);
        for (i = 0; i < n; i++) {
            int32_t w = 30 + (int32_t)e * 80 / 100 + (int32_t)i * 6, cy = 20 + (int32_t)i * 52 / (int32_t)n;
            for (x = 120 - w; x <= 120 + w; x++) {
                int32_t k = 255 - (x > 120 ? x - 120 : 120 - x) * 255 / w, wy = cy + SIN96[((uint32_t)x * 2u + (now >> 6) * (1u + b / 30u) + i * 19u) % 96u] * (int32_t)b / 1200;
                light_px(x, wy, (uint32_t)k * (120u + c) / 300u, 30, 12, 30);
                light_px(x, wy + 1, (uint32_t)k * (120u + c) / 600u, 30, 12, 30);
                light_px(x, wy - 1, (uint32_t)k * (120u + c) / 600u, 30, 12, 30);
            }
        }
    } else if (inst == I_DRONE && sub == 0u) { /* STACK: detune, fifth, octave, sub: four glows rising from below, the sub the deepest and widest, detune splitting each in two */
        static const uint8_t lv[4] = {100, 0, 0, 0};
        uint32_t vals[4];
        ed_sky(40, 0);
        vals[0] = e, vals[1] = c, vals[2] = b, vals[3] = lv[0];
        for (i = 0; i < 4u; i++) {
            int32_t rad = 18 + (int32_t)(4u - i) * 14, cy = 100 + 20 - (int32_t)i * 8, split = (int32_t)a * 16 / 100;
            uint32_t amt = 24u + vals[i] / 2u + act / 6u;
            glow_at(120 - split, cy, rad, ACC2, amt);
            if (split > 1)
                glow_at(120 + split, cy, rad, ACC1, amt);
        }
    } else if (inst == I_DRONE) {            /* GRAIN: breath, drive, drift, noise: the glow in the deep: breath its pulse, drive its size, drift its sway, noise the bubbles */
        int32_t cx = 120 + SIN96[(now >> 8) % 96u] * (int32_t)c / 400, cy = 118, R = 60 + (int32_t)b * 70 / 100;
        uint32_t pw = 120u + (uint32_t)(SIN96[(now * (2u + a / 12u) >> 8) % 96u] + 100) * 100u / 200u + act / 3u;
        static struct { int16_t x, y16; uint8_t v, on; } bub[10];
        uint32_t sd;
        for (y = 0; y < 100; y++)
            row8(y, 4, 22 - y / 8, 26 - y / 8);
        for (y = 0; y < 100; y++)
            for (x = 0; x < 240; x++) {
                int32_t dx = x - cx, dy = y - cy;
                uint32_t d2 = (uint32_t)(dx * dx + dy * dy), r2 = (uint32_t)(R * R), k;
                if (d2 >= r2)
                    continue;
                k = (r2 - d2) * 255u / r2;
                light_px(x, y, k * k / 255u * pw / 255u, 9, 56, 26);
            }
        sd = now;
        if (e > 3u && ((sd * 2654435761u >> 16) & 255u) < e / 4u + 2u)
            for (i = 0; i < 10u; i++)
                if (!bub[i].on) {
                    bub[i].on = 1; bub[i].x = (int16_t)(cx - 40 + (int32_t)((sd >> 3) % 80u)); bub[i].y16 = 100 * 16; bub[i].v = (uint8_t)(8u + (sd >> 5) % 8u);
                    break;
                }
        for (i = 0; i < 10u; i++) {
            if (!bub[i].on)
                continue;
            bub[i].y16 = (int16_t)(bub[i].y16 - bub[i].v);
            if (bub[i].y16 < 8 * 16) {
                bub[i].on = 0;
                continue;
            }
            light_px(bub[i].x + SIN96[((now >> 5) + i * 17u) % 96u] / 40, bub[i].y16 / 16, 200u, 22, 62, 30);
        }
    } else if (inst == I_TEXTURE && sub == 0u) { /* WEATHER: color, width, gust, depth: the wind on the water: colour tints the sky, width the wavelength, gust the height, depth the rows */
        int32_t rows = 2 + (int32_t)e * 3 / 100, j, hz = 44;
        static int32_t drift;
        static uint32_t t0;
        uint32_t dt = now - t0 > 200u ? 200u : now - t0;
        t0 = now;
        drift += (int32_t)(dt * (6u + c / 3u));
        ed_sky(hz, a);
        for (j = 0; j < rows; j++)
            for (x = 0; x < 240; x++) {
                float ph = (float)x * (0.18f - (float)b * 0.0014f) + (float)j * 2.1f + (float)drift * (1.0f / 3000.0f);
                int32_t wy = hz + 5 + j * (46 / rows) + (int32_t)(fm_sinf(ph) * (0.5f + (float)c * 0.05f) * (1.0f + (float)j * 0.3f) + 100.5f) - 100;
                if (wy > 98)
                    continue;
                light_px(x, wy, 70u + c / 2u + act / 4u, 9, 56, 26);
                light_px(x, wy + 1, 25u, 9, 56, 26);
            }
    } else {                                 /* DUST: crackle, pitched, move, hiss: glints on the water: crackle how many, pitched how many are bright, move how they slide, hiss a veil */
        uint32_t sd = 31337u, n = 6u + a * 40u / 100u;
        ed_sky(44, 0);
        for (q = 0; q < n; q++) {
            int32_t sx, sy;
            uint32_t life = (now >> 6) * (1u + q % 3u) + q * 29u;
            sd = sd * 1103515245u + 12345u; sx = (int32_t)((sd >> 8) % 240u);
            sd = sd * 1103515245u + 12345u; sy = 48 + (int32_t)((sd >> 8) % 48u);
            sx = (sx + (int32_t)(now * c / 3000u) * (1 + (int32_t)(q % 2u))) % 240;
            if (SIN96[life % 96u] < 20)
                continue;
            light_px(sx, sy, (q * 100u / n) < b ? 255u : 120u, 25, 60, 29);
            if ((q * 100u / n) < b) {
                light_px(sx - 1, sy, 90u, 25, 60, 29);
                light_px(sx + 1, sy, 90u, 25, 60, 29);
            }
        }
        for (y = 44; y < 100; y++)
            for (x = (y & 1); x < 240; x += 6)
                if (((uint32_t)(x * 7 + y * 13) * 2654435761u >> 24) < e)
                    light_px(x, y, 22u, 9, 40, 20);
    }
    (void)i;
}
/* ---- ENV and LFO pages: a smooth curve with a glow, drawn to a sixteenth of a pixel ---- */
static void soft_plot(int32_t x, int32_t y16, uint32_t k, uint32_t cr, uint32_t cg, uint32_t cb)   /* a point at y16/16, split over two pixels */
{
    int32_t y = y16 >> 4, f = y16 & 15;
    light_px(x, y, k * (uint32_t)(16 - f) / 16u, cr, cg, cb);
    light_px(x, y + 1, k * (uint32_t)f / 16u, cr, cg, cb);
}
/* one column of a curve whose edge is at y16: the body fades down from the edge, the edge is bright and bloomed */
static void curve_col(int32_t x, int32_t y16, int32_t base, uint32_t body, uint32_t br, uint32_t bg, uint32_t bb)
{
    int32_t y, top = (y16 + 15) >> 4;
    for (y = top; y < base; y++) {
        uint32_t depth = (uint32_t)(y - top), k = body * (uint32_t)(90 - (int32_t)(depth > 89u ? 89u : depth)) / 90u;
        light_px(x, y, k, br, bg, bb);
    }
    soft_plot(x, y16, 255u, 9, 56, 26);                 /* the edge, two pixels thick, bloomed */
    soft_plot(x, y16 + 16, 255u, 9, 56, 26);
    soft_plot(x, y16 - 32, 110u, 5, 36, 20);
    soft_plot(x, y16 - 64, 45u, 3, 20, 12);
    soft_plot(x, y16 + 48, 60u, 5, 36, 20);
}
static void bell_ground(void)
{
    int32_t gy;
    for (gy = 0; gy < 100; gy++)
        ground_row(gy, (uint32_t)gy);
}
/* the four stages of an envelope over 232 columns: the curve, a grid, the stage dividers, a node at each corner, A D S R over each stage */
static void env_pic(uint32_t a, uint32_t dc, uint32_t s, uint32_t r, uint32_t scale, uint32_t body)
{
    int32_t wa = 14 + (int32_t)a * 50 / 100, wd = 14 + (int32_t)dc * 50 / 100, ws = 34, wr = 14 + (int32_t)r * 50 / 100, x, q;
    int32_t tot = wa + wd + ws + wr, hmax = 84 * (int32_t)scale / 100, sh = (int32_t)s * hmax / 100;
    static const char *const L[4] = {"ATTACK", "DECAY", "SUSTAIN", "RELEASE"};
    static const uint8_t ST_R[4] = {0, 0, 6, 14}, ST_G[4] = {52, 44, 34, 22}, ST_B[4] = {26, 30, 34, 40};   /* a body colour for each stage: teal to violet */
    int32_t xs[5];
    bell_ground();
    xs[0] = 4;
    xs[1] = 4 + wa * 232 / tot;
    xs[2] = 4 + (wa + wd) * 232 / tot;
    xs[3] = 4 + (wa + wd + ws) * 232 / tot;
    xs[4] = 236;
    for (q = 1; q < 4; q++)                                          /* a faint grid at a quarter, a half, three quarters */
        cv_rect(4, 96 - 21 * q, 232, 1, PAL5);
    cv_rect(4, 96, 232, 1, PAL0);                                    /* the floor */
    for (x = 0; x < 232; x++) {
        int32_t u = x * tot / 232, uf = x * tot * 16 / 232, y16, h16, st = u < wa ? 0 : u < wa + wd ? 1 : u < wa + wd + ws ? 2 : 3;
        if (st == 0)
            h16 = hmax * 16 * uf / (wa * 16);
        else if (st == 1)
            h16 = hmax * 16 - (hmax - sh) * 16 * (uf - wa * 16) / (wd * 16);
        else if (st == 2)
            h16 = sh * 16;
        else
            h16 = sh * 16 * (tot * 16 - uf) / (wr * 16);
        if (h16 < 0)
            h16 = 0;
        y16 = (96 << 4) - h16;
        curve_col(4 + x, y16, 96, body, ST_R[st], ST_G[st], ST_B[st]);
    }
    for (q = 1; q < 4; q++)                                          /* where one stage hands over to the next */
        cv_rect(xs[q], 10, 1, 86, PAL3);
    glow_at(xs[1], 96 - hmax, 8, ACC3, 230u);                        /* the corners: the top of the attack, the foot of the decay, the end of the hold */
    glow_at(xs[2], 96 - sh, 8, ACC3, 200u);
    glow_at(xs[3], 96 - sh, 8, ACC3, 200u);
    for (q = 0; q < 4; q++) {
        int32_t mid = (xs[q] + xs[q + 1]) / 2, w = text_w(&FONT_T, L[q]);
        cv_text(clamp(mid - w / 2, 2, 238 - w), 2, &FONT_T, L[q], q == 2 ? ACC1 : ACC2);
    }
}
/* one LFO: a few cycles of its shape (rate the number of cycles, depth the height), a faint centre line */
static uint32_t lfo_hash(uint32_t i) { i = i * 2654435761u + 12345u; i ^= i >> 15; i *= 2246822519u; return (i >> 8) & 0xFFFFu; }
static void lfo_pic(uint32_t rate, uint32_t depth, uint32_t shape)
{
    int32_t x, amp = 6 + (int32_t)depth * 40 / 100, cy = 50, prev16 = 0;
    uint32_t cyc10 = 10u + rate * 60u / 100u;
    bell_ground();
    cv_rect(4, cy, 232, 1, PAL3);
    for (x = 0; x < 232; x++) {
        uint32_t ph = (uint32_t)x * cyc10 * 1024u / 2320u, t = ph % 1024u, i = ph / 1024u;
        int32_t v, y16, a;
        switch (shape) {
        case 0: v = sin96(t * 96u / 1024u); break;
        case 1: v = t < 512u ? -100 + (int32_t)t * 200 / 512 : 100 - ((int32_t)t - 512) * 200 / 512; break;
        case 2: v = -100 + (int32_t)t * 200 / 1024; break;
        case 3: v = t < 512u ? 100 : -100; break;
        case 4: v = (int32_t)(lfo_hash(i) % 201u) - 100; break;
        default: {                                                   /* drift: a smooth walk between random points */
            int32_t v0 = (int32_t)(lfo_hash(i) % 201u) - 100, v1 = (int32_t)(lfo_hash(i + 1u) % 201u) - 100, f = (int32_t)t * 100 / 1024;
            int32_t sm = f * f * (300 - 2 * f) / 10000;                  /* smoothstep, 0..100 */
            v = v0 + (v1 - v0) * sm / 100;
            break;
        }
        }
        y16 = (cy << 4) - v * amp * 16 / 100;
        if (x && (shape == 3u || shape == 4u) && (y16 > prev16 + 160 || y16 < prev16 - 160)) {   /* the vertical edge of a step */
            int32_t lo = y16 < prev16 ? y16 : prev16, hi = y16 < prev16 ? prev16 : y16, yy;
            for (yy = lo; yy <= hi; yy += 16)
                soft_plot(4 + x, yy, 200u, 9, 56, 26);
        }
        prev16 = y16;
        a = (y16 >> 4) < cy ? y16 >> 4 : cy;
        for (; a < ((y16 >> 4) < cy ? cy : y16 >> 4); a++)            /* the fill between the line and the centre */
            light_px(4 + x, a, 38u, 0, 28, 14);
        soft_plot(4 + x, y16, 255u, 9, 56, 26);
        soft_plot(4 + x, y16 - 32, 80u, 5, 36, 20);
        soft_plot(4 + x, y16 + 32, 80u, 5, 36, 20);
    }
}
static float amb_sqrt(float v)
{
    float g = v > 1.0f ? v * 0.5f : 1.0f;
    int i;
    for (i = 0; i < 6; i++)
        g = 0.5f * (g + v / g);
    return g;
}
/* the filter: a smooth two-pole response on a log frequency axis, the resonance a peak at the cutoff, a ghost where the envelope opens it */
static float filt_y(float xf, float fc, float q)
{
    float u = (xf + 4.0f) / fc, d = 1.0f - u * u, m = 1.0f / amb_sqrt(d * d + u * u / (q * q)), y;
    if (m > 1.5f) m = 1.5f + (m - 1.5f) * 0.35f;          /* a tall resonance is squeezed, not cut off at the top */
    y = 88.0f - 16.0f * m;
    if (u > 1.0f)                                         /* the slope falls faster: it leaves the picture */
        y += (u - 1.0f) * 220.0f;
    return y < 4.0f ? 4.0f : y > 95.0f ? 95.0f : y;
}
static void filter_pic(uint32_t cut, uint32_t res, uint32_t keyt, uint32_t amt)
{
    int32_t pass, x, s;
    float q = 0.7f + (float)res * 0.032f;       /* up to about 3.9: a round peak, not a spike */
    float fc0 = 20.0f + (float)cut * 1.9f + ((float)keyt - 50.0f) / 6.0f;
    bell_ground();
    for (x = 40; x < 232; x += 48)
        cv_rect(4 + x, 4, 1, 92, GND_B);
    for (pass = 1; pass >= 0; pass--) {
        float fc = pass ? fc0 + (float)amt * (222.0f - fc0) / 200.0f : fc0;
        if (!pass)
            for (x = 0; x < 232; x++) {                     /* the fill under the curve */
                int32_t a, yb = (int32_t)filt_y((float)x, fc, q);
                for (a = yb; a < 96; a++)
                    light_px(4 + x, a, 30u, 0, 26, 14);
            }
        for (s = 0; s < 232 * 4; s++) {                     /* the line: points a quarter pixel apart, each over four pixels, three deep */
            float xf = (float)s * 0.25f, y = filt_y(xf, fc, q);
            int32_t px = (int32_t)((xf + 4.0f) * 16.0f), py = (int32_t)(y * 16.0f), o;
            if (pass && (s & 31) >= 16)
                continue;                                    /* the ghost is dashed */
            for (o = -1; o <= 1; o++)
                splat(px, py + o * 11, pass ? 26u : 44u, pass ? 4u : 9u, pass ? 40u : 56u, pass ? 28u : 26u);
        }
    }
    glow_at(4 + (int32_t)fc0, 64, 8, ACC1, 90u);
}
/* a knob's small name over its big number: one that is too wide for its 56 px gets the long words short (AMOUNT, TRACK ...) */
static void knob_label(int32_t xx, const char *nm)
{
    char t[24];
    uint32_t i = 0, j;
    static const char *const LONG[][2] = {{"AMOUNT", "AMT"}, {"TRACK", "TRK"}, {"FEEDBACK", "FDBK"}, {"RESONANCE", "RES"}, {"DECAY", "DEC"}, {"REVERB", "VERB"}, {"SEND", "SND"}};
    if (nm[0] == 'D' && nm[1] == 'E' && nm[2] == 'L' && nm[5] == ' ' && nm[6] == 'S')   /* the mixer's "DELAY SEND" */
        nm = "DLY SEND";
    else if (nm[0] == 'D' && nm[1] == 'E' && nm[2] == 'L' && nm[5] == ' ' && nm[6])   /* "DELAY MIX": the page says DELAY */
        nm += 6;
    if (nm[0] == 'L' && nm[1] == 'F' && nm[2] == 'O' && nm[4] == ' ' && nm[5])   /* "LFO1 RATE": the page says LFO 1 */
        nm += 5;
    for (; nm[i] && i < 22u; i++)
        t[i] = nm[i];
    t[i] = 0;
    for (j = 0; text_w(&FONT_XS, t) > 52 && j < 7u; j++) {
        uint32_t n = 0, m = 0, k;
        while (LONG[j][0][n]) n++;
        for (k = 0; t[k]; k++) {
            for (m = 0; m < n && t[k + m] == LONG[j][0][m]; m++) {}
            if (m == n) {
                char u[24];
                uint32_t q = 0, z;
                for (z = 0; z < k; z++) u[q++] = t[z];
                for (z = 0; LONG[j][1][z]; z++) u[q++] = LONG[j][1][z];
                for (z = k + n; t[z]; z++) u[q++] = t[z];
                u[q] = 0;
                for (z = 0; z <= q; z++) t[z] = u[z];
                break;
            }
        }
    }
    cv_text(xx - text_w(&FONT_XS, t) / 2, 103, &FONT_XS, t, ACC2);
}
static void bell_draw(uint32_t pg, uint32_t sub)
{
    const uint8_t *p = sc.tp[cur_trk];
    uint8_t pt[232];
    uint32_t k, nk = 4;
    int32_t x, cx = 120, cy = 48;
    char t[16];
    cv_rect(0, 0, 240, 100, PAL5);
    clip_y = 100u;
    if (pg == PG_ENV && sub == 0u) {         /* AMP: the curve of the loudness */
        env_pic(p[TP_ATK], p[TP_DEC], p[TP_SUS], p[TP_REL], 100u, 200u);
    } else if (pg == PG_ENV) {               /* FILTER ENV: its own curve, as tall as the amount (set on EDIT 3) says */
        env_pic(p[TP_FATK], p[TP_FDEC], p[TP_FSUS], p[TP_FREL], 12u + p[TP_FENV] * 88u / 100u, 200u);
    } else if (pg == PG_LFO) {               /* the LFO: its shape at its rate and depth */
        lfo_pic(p[TP_L1RATE + 4u * sub], p[TP_L1DEP + 4u * sub], p[TP_L1SHP + 4u * sub]);
    } else if (sub < 2u && p[TP_INST] != I_BELL) {
        inst_pic(p, sub);
    } else if (sub == 0u) {                  /* METAL: smooth rings and a glow, drawn pixel by pixel (see bell_metal) */
        bell_metal(p);
    } else if (sub == 1u) {                  /* STRIKE: eight partials as bars: strike the height, partial how many sound, spread the gaps, tone the colour */
        uint32_t strike = p[TP_P4], part = p[TP_P5], spread = p[TP_P6], tone = p[TP_P7], i;
        int32_t gap = 8 + (int32_t)spread * 14 / 100;
        ed_sky(70, 0);
        for (i = 0; i < 8u; i++) {
            int32_t bx = 120 - (8 * (10 + gap)) / 2 + (int32_t)i * (10 + gap), h = (14 + (int32_t)strike * 78 / 100) * (100 - (int32_t)i * 9) / 100;
            uint16_t c = mixc(ACC2, RGB(201, 243, 238), tone);
            if ((int32_t)i * 100 / 8 >= (int32_t)part + 12)
                c = PAL5, h = h / 3;
            cv_rect(bx, 96 - h, 10, h, c);
        }
    } else {                                 /* FILTER: the response: flat, a peak at the cutoff, then down; env amount a ghost where it opens to */
        filter_pic(p[TP_CUT], p[TP_RES], p[TP_KEYT], p[TP_FENV]);
    }
    /* the four values, big, under the picture: a small name and the number, each centred in its segment */
    clip_y = 162u;
    knob_stripe();
    for (k = 0; k < nk; k++) {
        uint32_t ref = page_ref(pg, sub, k);
        int32_t xx = nk == 1u ? 120 : 30 + (int32_t)k * 60;   /* the segment's middle */
        {
            const char *nm = ref_name(ref);
            if (nm[0] == 'F' && nm[1] == 'I' && nm[2] == 'L' && nm[5] == 'R' && nm[6] == ' ')   /* "FILTER ATTACK": the page says FILTER */
                nm += 7;
            knob_label(xx, nm);
        }
        if (k == 2u && ref == TP_P2 && page_ref(pg, sub, 1) == TP_P1 && sc.tp[cur_trk][TP_INST] == I_BELL) {   /* the bell's DEPTH - DECAY: a small line, they are linked */
            int32_t x0 = 90 + text_w(&FONT_XS, ref_name(TP_P1)) / 2 + 5, x1 = 150 - text_w(&FONT_XS, ref_name(TP_P2)) / 2 - 5;
            if (x1 > x0)
                cv_rect(x0, 109, x1 - x0, 1, ACC2);
        }
        ref_text(ref, t);
        big_value(xx, t);
    }
}

/* FX 4, DELAY SYNC: the echoes on a time line, the beats of the tempo as faint ticks; each echo is quieter by the feedback,
 * the whole row by the mix, the tone sets how bright they are */
static void fx_sync_draw(void)
{
    uint32_t fb = sc.gp[GP_DFB], tone = sc.gp[GP_DTONE], mx = sc.gp[GP_DMIX], k, amp, beat_px;
    int32_t gy, x;
    uint32_t dl_px = (uint32_t)(fx_delay_seconds() * 232.0f / 1.6f + 0.5f);   /* the line shows 1.6 seconds */
    char t[16];
    for (gy = 0; gy < 100; gy++)
        ground_row(gy, (uint32_t)gy);
    beat_px = (uint32_t)(60.0f * 232.0f / 1.6f / (float)sc.gp[GP_TEMPO] + 0.5f);
    if (beat_px >= 6u)
        for (x = 4; x < 236; x += (int32_t)beat_px)
            cv_rect(x, 8, 1, 90, PAL3);                      /* the beats */
    cv_rect(4, 98, 232, 1, PAL0);
    amp = 40u + mx * 60u / 100u;                               /* the loudness of the first echo 40..100 */
    for (k = 0; k < 12u; k++) {
        int32_t xx = 4 + (int32_t)(k * dl_px), h;
        uint32_t bright, q;
        if (xx > 236)
            break;
        h = (int32_t)(k ? amp : 100u) * 84 / 100;
        for (q = 0; q < k; q++)              /* each echo is the feedback of the one before */
            h = h * (int32_t)(fb * 92u / 100u + 4u) / 100;
        if (h < 2)
            break;
        /* TONE: how bright the repeats stay. Low: they go dark and dull a little more with each echo; high: they stay bright and glowing */
        bright = k ? (uint32_t)clamp((int32_t)tone - (int32_t)k * (100 - (int32_t)tone) / 5, 0, 100) : 100u;
        glow_at(xx + 1, 98 - h / 2, 9, bright > 60u ? ACC3 : ACC2, k ? 20u + bright * 2u : 200u);
        cv_rect(xx, 98 - h, 3, h, k ? (bright > 85u ? mixc(ACC3, C_WHITE, (bright - 85u) * 6u) : mixc(GND_B, ACC3, bright)) : C_WHITE);
    }
    knob_stripe();
    for (k = 0; k < 4u; k++) {
        uint32_t ref = page_ref(PG_FX, 1, k);
        int32_t xx = 30 + (int32_t)k * 60;
        knob_label(xx, ref_name(ref));
        ref_text(ref, t);
        big_value(xx, t);
    }
}


/* ---- the boot splash (APP_SPLASH): a moon over a quiet sea, drawn in code in two strips, the name a bitmap from the font.
 * The whole 240 x 240 screen. The picture is done pixel by pixel in floats once, at boot, then the waves and the moon's light
 * are added as sub-pixel points. ---- */
#include "splash_title.h"
#define SP_HZ 128
static int32_t sp_oy;                    /* the strip's first row */
static void sp_add(int32_t x16, int32_t y16, uint32_t k, uint32_t cr, uint32_t cg, uint32_t cb)
{
    splat(x16, y16 - sp_oy * 16, k, cr, cg, cb);
}
static float sp_lerp(float a, float b, float t) { return a + (b - a) * t; }
static void sp_pixel(int32_t x, int32_t y, float *r, float *g, float *b)
{
    float t, pa, dx = (float)x - 120.0f, dy = (float)y - (float)(SP_HZ - 22), dd, gl, cov, fade;
    if (y < SP_HZ) {
        t = (float)y / (float)SP_HZ;
        *r = sp_lerp(4.0f, 33.0f, t); *g = sp_lerp(27.0f, 47.0f, t); *b = sp_lerp(21.0f, 69.0f, t);
        pa = 0.40f * (1.0f - (float)y / ((float)SP_HZ * 0.7f));         /* a discreet purple at the top */
        if (pa > 0.0f) { *r = sp_lerp(*r, 77.0f, pa); *g = sp_lerp(*g, 25.0f, pa); *b = sp_lerp(*b, 77.0f, pa); }
    } else {
        t = (float)(y - SP_HZ) / (float)(240 - SP_HZ);
        *r = sp_lerp(27.0f, 4.0f, t); *g = sp_lerp(58.0f, 27.0f, t); *b = sp_lerp(75.0f, 21.0f, t);
    }
    if (y > SP_HZ - 20 && y < SP_HZ + 8) {                                /* the haze on the horizon */
        float hh = (y < SP_HZ - 6 ? (float)(y - (SP_HZ - 20)) / 14.0f : 1.0f - (float)(y - (SP_HZ - 6)) / 14.0f) * 0.22f;
        if (hh > 0.0f) { *r = sp_lerp(*r, 76.0f, hh); *g = sp_lerp(*g, 224.0f, hh); *b = sp_lerp(*b, 210.0f, hh); }
    }
    dd = amb_sqrt(dx * dx + dy * dy);
    gl = 1.0f - dd / 58.0f;                                               /* the moon's glow */
    if (gl > 0.0f) { gl *= 0.26f * gl + 0.0f; *r += 76.0f * gl; *g += 224.0f * gl; *b += 210.0f * gl; }
    cov = 12.5f - dd;                                                     /* the disc, anti-aliased */
    if (cov > 0.0f) {
        cov = cov > 1.0f ? 1.0f : cov;
        *r = sp_lerp(*r, 201.0f, cov); *g = sp_lerp(*g, 243.0f, cov); *b = sp_lerp(*b, 238.0f, cov);
    }
    if (y == SP_HZ) { *r = 34.0f; *g = 170.0f; *b = 161.0f; }
    if (y > 170) {                                                        /* the name's ground: fades to black downwards */
        fade = 1.0f - (float)(y - 170) / 50.0f;
        fade = fade < 0.0f ? 0.0f : fade;
        *r *= fade; *g *= fade; *b *= fade;
    }
}
static float sp_wave(int32_t i, float x)
{
    return (float)(SP_HZ + 9 + i * 9) + fm_sinf(x * 0.05f + (float)i * 2.1f) * (1.0f + (float)i * 0.3f);
}
static void sp_strip(int32_t y0, int32_t h)
{
    static const int8_t BY[16] = {-8, 0, -6, 2, 4, -4, 6, -2, -5, 3, -7, 1, 7, -1, 5, -3};
    int32_t x, y, i;
    uint32_t seed = 4242u;
    sp_oy = y0;
    cv_begin(240, (uint32_t)h, C_BLACK);
    for (y = 0; y < h; y++)
        for (x = 0; x < 240; x++) {
            float r, g, b;
            int32_t d = BY[((y0 + y) & 3) * 4 + (x & 3)], rr, gg, bb;
            sp_pixel(x, y0 + y, &r, &g, &b);
            rr = ((int32_t)r + d) >> 3; gg = ((int32_t)g + d) >> 2; bb = ((int32_t)b + d) >> 3;
            rr = rr < 0 ? 0 : rr > 31 ? 31 : rr; gg = gg < 0 ? 0 : gg > 63 ? 63 : gg; bb = bb < 0 ? 0 : bb > 31 ? 31 : bb;
            cv_px[(uint32_t)y * cv_w + (uint32_t)x] = swap16((uint16_t)(rr << 11 | gg << 5 | bb));
        }
    for (i = 0; i < 64; i++) {                                            /* stars */
        int32_t sx, sy;
        seed = seed * 1103515245u + 12345u; sx = (int32_t)((seed >> 8) % 240u);
        seed = seed * 1103515245u + 12345u; sy = (int32_t)((seed >> 8) % (uint32_t)(SP_HZ - 12));
        if (sy >= y0 && sy < y0 + h)
            light_px(sx, sy - y0, 70u + (uint32_t)(i % 4) * 30u, 24, 48, 24);
    }
    for (i = 0; i < 6; i++)                                               /* the waves, faint */
        for (x = 0; x < 240; x++)
            sp_add(x * 16, (int32_t)(sp_wave(i, (float)x) * 16.0f), 52u, 9u, 56u, 26u);
    for (i = 0; i < 5; i++) {                                             /* the moon's light on the crests: thin, staggered, tapering; not on the wave above the name */
        float tt = (float)i / 4.0f, w = 30.0f * (1.0f - tt * 0.5f), off = (float)(i % 2 ? 1 : -1) * (3.0f + tt * 4.0f), xf;
        for (xf = 120.0f + off - w; xf <= 120.0f + off + w; xf += 1.0f) {
            float k = 1.0f - fm_fabsf(xf - 120.0f - off) / w;
            sp_add((int32_t)(xf * 16.0f), (int32_t)(sp_wave(i, xf) * 16.0f), (uint32_t)(250.0f * k * (1.0f - tt * 0.3f)), 29u, 63u, 31u);
            sp_add((int32_t)(xf * 16.0f), (int32_t)(sp_wave(i, xf) * 16.0f) + 12, (uint32_t)(110.0f * k * (1.0f - tt * 0.3f)), 29u, 63u, 31u);
        }
    }
    {   /* the name */
        int32_t tx = (240 - (int32_t)SPL_TW) / 2, ty = 192;
        for (y = 0; y < (int32_t)SPL_TH; y++) {
            int32_t cy = ty + y - y0;
            if (cy < 0 || cy >= h)
                continue;
            for (x = 0; x < (int32_t)SPL_TW; x++) {
                uint32_t a = SPL_TITLE[y * (int32_t)SPL_TW + x], v, r, g, b;
                if (!a)
                    continue;
                v = swap16(cv_px[(uint32_t)cy * cv_w + (uint32_t)(tx + x)]);
                r = ((v >> 11) * (255u - a) + 25u * a) / 255u;            /* c9f3ee in 565: 25, 60, 29 */
                g = (((v >> 5) & 63u) * (255u - a) + 60u * a) / 255u;
                b = ((v & 31u) * (255u - a) + 29u * a) / 255u;
                cv_px[(uint32_t)cy * cv_w + (uint32_t)(tx + x)] = swap16((uint16_t)(r << 11 | g << 5 | b));
            }
        }
    }
    cv_blit(0, (uint32_t)y0);
}
void app_splash(void)
{
    sp_strip(0, 120);
    sp_strip(120, 120);
}

/* ---- the HOME scene: the splash's moon over water, each track an element of it, moving with what plays ----
 * bell: moons (the first full, the next ones crescents); texture: the wind, it agitates the water; pluck: stars;
 * pad: purple haze; drone: a glow in the dark deep with bubbles. Drawn in the 240x162 middle area. */
#define HS_HZ 84
#define HS_DEEP 120                         /* the dark band the drone lives in (and the bubbles stay inside) */
static uint8_t hs_act[NTRK], hs_last[NTRK], hs_agit;
static int32_t hs_drift, hs_dir = 1;        /* the water's drift phase (1/256 rad) and its direction */
static uint32_t hs_seed = 12345u, hs_t0;
static struct { int16_t x, y16; uint8_t v, s, on; } hs_bub[12];
static uint32_t hs_rnd(void)
{
    hs_seed ^= hs_seed << 13; hs_seed ^= hs_seed >> 17; hs_seed ^= hs_seed << 5;
    return hs_seed;
}
static void row8(int32_t gy, int32_t r, int32_t g, int32_t b)   /* a dithered row from 8-bit channels */
{
    static const int8_t BY[16] = {-8, 0, -6, 2, 4, -4, 6, -2, -5, 3, -7, 1, 7, -1, 5, -3};
    int32_t x;
    r = r < 0 ? 0 : r > 255 ? 255 : r; g = g < 0 ? 0 : g > 255 ? 255 : g; b = b < 0 ? 0 : b > 255 ? 255 : b;
    for (x = 0; x < 240; x++) {
        int32_t d = BY[(gy & 3) * 4 + (x & 3)], rr = (r + d) >> 3, gg = (g + d) >> 2, bb = (b + d) >> 3;
        rr = rr < 0 ? 0 : rr > 31 ? 31 : rr; gg = gg < 0 ? 0 : gg > 63 ? 63 : gg; bb = bb < 0 ? 0 : bb > 31 ? 31 : bb;
        cv_px[(uint32_t)gy * cv_w + (uint32_t)x] = swap16((uint16_t)(rr << 11 | gg << 5 | bb));
    }
}
static int32_t hs_fade(int32_t y)           /* 0..255: the water goes to black going down, where the title would be */
{
    return y <= 104 ? 0 : y >= 148 ? 255 : (y - 104) * 255 / 44;
}
static int32_t hs_wave(int32_t i, int32_t x, int32_t amp256)
{
    return HS_HZ + 6 + i * 6 + (int32_t)(fm_sinf((float)x * 0.05f + (float)i * 2.1f + (float)hs_drift * (1.0f / 256.0f)) * (1.0f + (float)i * 0.3f) * (float)amp256 * (1.0f / 256.0f) + 100.5f) - 100;
}
static void home_scene(void)
{
    uint32_t now = plat_ms(), dt = now - hs_t0, k, nb = 0, np = 0, nt = 0, haz = 0, pad = 0, drone = 0, ag = 0, i;
    int32_t y, x, amp;
    uint8_t cnt[NINST] = {0};
    if (dt > 200u)
        dt = 200u;
    hs_t0 = now;
    for (k = 0; k < NTRK; k++) {            /* each track's activity: a note starts it at full, it fades; held voices keep it up */
        uint8_t n = trk_active[k];
        uint32_t inst = sc.tp[k][TP_INST];
        if (n > hs_last[k]) {
            hs_act[k] = 255;
            if (inst == I_TEXTURE && (hs_rnd() & 7u) < 3u)
                hs_dir = -hs_dir;           /* the wind may turn round */
        } else {
            uint32_t floor_ = n && (inst == I_DRONE || inst == I_PAD) ? 150u : 0u;
            uint32_t v = hs_act[k] > dt / 4u ? hs_act[k] - dt * (4u + hs_act[k] / 24u) / 32u : 0u;
            hs_act[k] = (uint8_t)(v > floor_ ? v : floor_);
            if (hs_act[k] > 250u)
                hs_act[k] = 250;
        }
        hs_last[k] = n;
        if (inst == I_TEXTURE && hs_act[k] > ag)
            ag = hs_act[k];
        if (inst == I_PAD && hs_act[k] > pad)
            pad = hs_act[k];
        if (inst == I_DRONE && hs_act[k] > drone)
            drone = hs_act[k];
        haz |= inst == I_PAD ? 1u : 0u;
        nt += inst == I_TEXTURE;
        np += inst == I_PAD;
        nb += inst == I_BELL;
    }
    (void)nt; (void)np; (void)nb;
    hs_agit = (uint8_t)(hs_agit + ((int32_t)ag - (int32_t)hs_agit) * (int32_t)(dt > 100u ? 100u : dt) / 160);
    hs_drift += hs_dir * (int32_t)(dt * hs_agit / 100u);   /* the water moves only while the wind blows */
    amp = 256 + (int32_t)hs_agit * 2;
    cv_begin(240, 162, C_BLACK);
    for (y = 0; y < 162; y++) {             /* the sky, the haze, the water fading to black */
        int32_t r, g, b, t8;
        if (y < HS_HZ) {
            int32_t pf, hz;
            t8 = y * 255 / HS_HZ;
            r = 12 + (20 - 12) * t8 / 255; g = 10 + (57 - 10) * t8 / 255; b = 34 + (74 - 34) * t8 / 255;
            pf = (40 + (haz ? 60 + (int32_t)pad / 4 : 0)) * (255 - t8) / 255;        /* purple at the top, more with a pad */
            r += (77 - r) * pf / 255; g += (25 - g) * pf / 255; b += (77 - b) * pf / 255;
            hz = y > HS_HZ - 18 ? (y - (HS_HZ - 18)) * (28 + (haz ? (int32_t)pad / 5 : 0)) / 18 : 0;   /* teal haze on the horizon */
            r += (34 - r) * hz / 255; g += (170 - g) * hz / 255; b += (161 - b) * hz / 255;
            row8(y, r, g, b);
        } else if (y == HS_HZ) {
            row8(y, 34, 170, 161);
        } else {
            int32_t f = hs_fade(y);
            t8 = (y - HS_HZ) * 255 / (162 - HS_HZ);
            r = 11 + (4 - 11) * t8 / 255; g = 82 + (27 - 82) * t8 / 255; b = 91 + (21 - 91) * t8 / 255;
            row8(y, r * (255 - f) / 255, g * (255 - f) / 255, b * (255 - f) / 255);
        }
    }
    for (k = 0, i = 0; k < NTRK; k++) {     /* the moons: one for each bell, in order: full, then crescents */
        static const int8_t MX[3] = {120, 52, 188}, MY[3] = {58, 34, 28}, MR[3] = {13, 9, 7};
        uint32_t v, a = hs_act[k];
        int32_t cx, cy, r, j, ox, oy;
        if (sc.tp[k][TP_INST] != I_BELL)
            continue;
        v = i++ % 3u;
        cx = MX[v]; cy = MY[v]; r = MR[v];
        glow_at(cx, cy, r * 3 > 30 ? 30 : r * 3, ACC3, 60u + a / 2u);
        for (oy = -r; oy <= r; oy++)
            for (ox = -r; ox <= r; ox++) {
                int32_t cutx = ox - (v == 1u ? r * 55 / 100 : v == 2u ? r * 80 / 100 : 0), cuty = oy + 1, cr2 = v == 1u ? r * 9 / 10 : r * 95 / 100;
                if (ox * ox + oy * oy > r * r + r / 2)
                    continue;
                if (v && cutx * cutx + cuty * cuty <= cr2 * cr2)
                    continue;
                cv_pset(cx + ox, cy + oy, RGB(201, 243, 238));
            }
        for (j = 0; j < 3 && a > 20u; j++) {    /* rings spreading from the strike */
            int32_t rr = r + 3 + j * 5 * (300 - (int32_t)a) / 255, q;
            for (q = 0; q < 64; q++)
                light_px(cx + rr * cos96((uint32_t)q * 3u / 2u) / 100, cy - rr * sin96((uint32_t)q * 3u / 2u) / 100, a * (3u - (uint32_t)j) / 12u, 9, 56, 26);
        }
    }
    for (k = 0, i = 0; k < NTRK; k++) {     /* stars: the plucks */
        uint32_t a = hs_act[k], q, cntq;
        uint32_t sd;
        if (sc.tp[k][TP_INST] != I_PLUCK)
            continue;
        cntq = 34u + (i % 3u) * 22u;
        sd = 7u + i * 13u;
        i++;
        for (q = 0; q < cntq; q++) {
            int32_t sx, sy;
            uint32_t tw;
            sd = sd * 1103515245u + 12345u; sx = (int32_t)((sd >> 8) % 240u);
            sd = sd * 1103515245u + 12345u; sy = (int32_t)((sd >> 8) % (HS_HZ - 14u));
            tw = (uint32_t)(110 + SIN96[((now >> 5) * (1u + q % 3u) + q * 11u) % 96u]) ;
            light_px(sx, sy, (50u + a * 110u / 255u) * tw / 210u, 24, 48, 24);
        }
    }
    {   /* the water's waves, always there; the wind makes them taller and brighter. The moon's light on the crests */
        int32_t rows = 6 + (int32_t)hs_agit / 100, j;
        for (j = 0; j < rows; j++)
            for (x = 0; x < 240; x++) {
                int32_t wy = hs_wave(j, x, amp), f = hs_fade(wy);
                light_px(x, wy, (uint32_t)((34 + hs_agit / 3) * (255 - f) / 255), 9, 56, 26);
            }
        for (k = 0, i = 0; k < NTRK; k++) {
            static const int8_t MX[3] = {120, 52, 188};
            uint32_t v, a = hs_act[k];
            int32_t nr, mx;
            if (sc.tp[k][TP_INST] != I_BELL)
                continue;
            v = i++ % 3u;
            mx = MX[v];
            nr = v == 0u ? 5 : 3;
            for (j = 0; j < nr; j++) {
                int32_t w = (v == 0u ? 30 : 16) * (8 - j) / 8, off = (j & 1 ? 1 : -1) * (3 + j);
                for (x = mx + off - w; x <= mx + off + w; x++) {
                    int32_t kk = 255 - (x > mx + off ? x - mx - off : mx + off - x) * 255 / w, wy = hs_wave(j, x, amp), f = hs_fade(wy);
                    uint32_t i1 = (uint32_t)((140 + (int32_t)a * 100 / 255) * kk / 255 * (255 - f) / 255 * (10 - j) / 10);
                    light_px(x, wy, i1, 25, 60, 29);
                    light_px(x, wy + 1, i1 * 2u / 5u, 25, 60, 29);
                }
            }
        }
    }
    {   /* the deep: a leviathan's glow rising from below the screen, bubbles only while the drone plays, inside the band */
        uint32_t pw = 40u + drone * 3u / 4u + (uint32_t)(SIN96[(now >> 6) % 96u] + 100) / 10u;
        int32_t cx = 120 + SIN96[(now >> 8) % 96u] / 4, cy = 215, R = 115, b;
        for (y = HS_DEEP; y < 162; y++)
            for (x = 0; x < 240; x++) {
                int32_t dx = x - cx, dy = y - cy;
                uint32_t d2 = (uint32_t)(dx * dx + dy * dy), r2 = (uint32_t)(R * R), q;
                if (d2 >= r2)
                    continue;
                q = (r2 - d2) * 255u / r2;
                light_px(x, y, q * q / 255u * pw / 255u, 9, 56, 26);
            }
        if (drone > 12u && (hs_rnd() & 255u) < drone / 3u) {
            for (b = 0; b < 12; b++)
                if (!hs_bub[b].on) {
                    hs_bub[b].on = 1; hs_bub[b].x = (int16_t)(cx + (int32_t)(hs_rnd() % 110u) - 55); hs_bub[b].y16 = 162 * 16;
                    hs_bub[b].v = (uint8_t)(9u + hs_rnd() % 9u); hs_bub[b].s = (uint8_t)(hs_rnd() & 1u);
                    break;
                }
        }
        for (b = 0; b < 12; b++) {
            int32_t by, u;
            if (!hs_bub[b].on)
                continue;
            hs_bub[b].y16 = (int16_t)(hs_bub[b].y16 - (int32_t)(hs_bub[b].v * dt / 60u));
            by = hs_bub[b].y16 / 16;
            u = (162 - by) * 255 / (162 - HS_DEEP);
            if (u >= 215) {
                hs_bub[b].on = 0;
                continue;
            }
            light_px(hs_bub[b].x + (SIN96[((now >> 5) + (uint32_t)b * 17u) % 96u] * u / 255) / 40, by, (uint32_t)(255 - u * 6 / 5) * 3u / 4u, 22, 62, 30);
            if (hs_bub[b].s)
                light_px(hs_bub[b].x + 1, by, (uint32_t)(255 - u * 6 / 5) / 2u, 22, 62, 30);
        }
    }
}

/* SAV page 3: the whole screen is the scene's QR code (dark modules on white, 3 to 4 px a module), no header or footer */
static void qr_screen(void)
{
    uint32_t side = qr_build(), strip, s, ox, mx, my;
    for (strip = 0; strip < 2u; strip++) {
        int32_t y0 = (int32_t)strip * 120;
        cv_begin(240, 120, RGB(255, 255, 255));
        if (!side) {
            cv_text(120 - text_w(&FONT_S, "TOO BIG FOR A QR") / 2, 40, &FONT_S, "TOO BIG FOR A QR", C_BLACK);
        } else {
            s = 240u / (side + 2u);
            ox = (240u - side * s) / 2u;
            for (my = 0; my < side; my++) {
                int32_t ys = (int32_t)(ox + my * s) - y0, ya = ys < 0 ? 0 : ys, yb = ys + (int32_t)s > 120 ? 120 : ys + (int32_t)s;
                if (yb <= ya)
                    continue;
                for (mx = 0; mx < side; mx++)
                    if (qr_get(qr_m, mx, my))
                        cv_rect((int32_t)(ox + mx * s), ya, (int32_t)s, yb - ya, C_BLACK);
            }
        }
        cv_blit(0, (uint32_t)y0);
    }
}

static void draw(void)
{
    if (ui.page == PG_SAV && ui.sub[PG_SAV] == 2u) {   /* the QR owns the screen: drawn once when the page opens */
        if (qr_stale) {
            qr_stale = 0;
            qr_screen();
        }
        return;
    }
    /* the tonal voices (1-3) warm, the background voices (4, 5) cool */
    static const uint16_t TCOL[NTRK] = {RGB(76, 224, 210), RGB(34, 170, 161), RGB(140, 215, 170), RGB(170, 90, 185),
                                        RGB(120, 60, 150)};
    char t[32];
    uint32_t k, now = plat_ms(), pg = ui.page, sub = ui.sub[pg];
    /* the header: the track and the page, or a message */
    if (ui.mid_only)                         /* an animation frame: only the middle changes */
        goto middle;
    cv_begin(240, 36, C_BLACK);
    if (now < ui.msg_until) {
        int32_t x = cv_text(8, 8, &FONT_B, ui.msg[0], C_WHITE);
        cv_text(x + 8, 8, &FONT_B, ui.msg[1], C_HI);
    } else {
        char n[2] = {(char)('1' + cur_trk), 0};
        t[0] = 0;
        text_cat(t, n);
        text_cat(t, " ");
        text_cat(t, INST_NAME[sc.tp[cur_trk][TP_INST]]);
        cv_rect(0, 0, 4, 36, TCOL[cur_trk]);
        cv_text(10, 2, &FONT_B, t, C_WHITE);
        for (k = 0; k < NTRK; k++) {         /* the six tracks, mid-header: the current one in its colour */
            int32_t x = 86 + (int32_t)k * 14 + (k >= 3u ? 8 : 0);   /* a gap between the tonal and background voices */
            char d[2] = {(char)('1' + k), 0};
            cv_rect(x, 3, 12, 14, k == cur_trk ? TCOL[k] : C_LINE);
            cv_text(x + 4, 4, &FONT_T, d, k == cur_trk ? C_BLACK : track_audible(k) ? C_GRAY : C_DIM);
            if (trk_active[k])
                cv_rect(x, 17, 12, 2, TCOL[k]);
        }
        t[0] = 0;
        text_cat(t, PG_NAME[pg]);
        if (pg_n(pg) > 1u) {
            char s[6] = {' ', (char)('1' + sub), '/', (char)('0' + pg_n(pg)), 0, 0};
            text_cat(t, s);
        }
        cv_text(232 - text_w(&FONT_B, t), 2, &FONT_B, t, C_HI);
        cv_text(10, 20, &FONT_XS, page_title(pg, sub), C_GRAY);
        t[0] = 0;
        proj_name(am_store.cur, t);
        if (sc_dirty)
            text_cat(t, " *");
        {                                    /* the load and the tempo go up here, whatever the footer shows */
            char c[8];
            int_text((int32_t)sc.gp[GP_TEMPO], c);
            text_cat(t, "  ");
            text_cat(t, c);
            text_cat(t, playing ? " BPM  CPU " : " STOP  CPU ");
            int_text((int32_t)plat_cpu_pct(), c);
            text_cat(t, c);
            text_cat(t, "%");
        }
        cv_text(232 - text_w(&FONT_XS, t), 20, &FONT_XS, t, C_DIM);
    }
    cv_blit(0, 0);
    /* the middle: HOME shows the six tracks, every other page its four values; in scale mode the footer is short, so
     * the middle is taller */
middle:
    cv_begin(240, 162, C_BLACK);
    if (pg == PG_MIX) {                      /* five strips: level, activity, M and S; the track's mix below */
        {
            int32_t gy;
            for (gy = 0; gy < 98; gy++)
                ground_row(gy, (uint32_t)gy * 100u / 98u);
        }
        for (k = 0; k < NTRK; k++) {
            int32_t x = 4 + (int32_t)k * 39, h = (int32_t)sc.tp[k][TP_LEVEL] * 56 / 100;
            uint32_t aud = track_audible(k), mu = sc.tp[k][TP_MUTE], so = sc.tp[k][TP_SOLO];
            char n[2] = {(char)('1' + k), 0};
            if (k == cur_trk)
                cv_rect(x - 2, 0, 38, 98, PAL3);
            cv_rect(x, 0, 34, 3, TCOL[k]);
            cv_text(x + 2, 4, &FONT_B, n, aud ? C_WHITE : C_DIM);
            cv_text(x + 14, 7, &FONT_T, INST_3[sc.tp[k][TP_INST]], aud ? C_GRAY : C_DIM);
            cv_rect(x + 4, 24, 8, 56, PAL5);
            {
                int32_t yy;
                for (yy = 0; yy < h; yy++)       /* the level: a rise from teal to bright, the track's own when it sounds */
                    cv_rect(x + 4, 79 - yy, 8, 1, aud ? mixc(PAL0, ACC3, (uint32_t)yy * 100u / 56u) : PAL3);
            }
            if (trk_active[k] && aud)
                glow_at(x + 24, 76, 9, ACC3, 230u);
            else
                cv_rect(x + 21, 73, 6, 6, PAL3);                                   /* sounding */
            cv_rect(x + 16, 26, 16, 14, mu ? PAL9 : PAL5);
            cv_text(x + 20, 26, &FONT_XS, "M", mu ? C_WHITE : PAL0);
            cv_rect(x + 16, 44, 16, 14, so ? ACC3 : PAL5);
            cv_text(x + 21, 44, &FONT_XS, "S", so ? C_BLACK : PAL0);
            cv_text(x + 2, 83, &FONT_T, aud ? "ON" : (mu ? "MUTED" : "OFF"), aud ? C_HI : C_DIM);
        }
        for (k = 0; k < 4u; k++) {
            uint32_t ref = PG_REF[PG_MIX][0][k];
            knob_label(30 + (int32_t)k * 60, ref_name(ref));
            ref_text(ref, t);
            big_value(30 + (int32_t)k * 60, t);
        }
    } else if (pg == PG_SEQ && sc.tp[cur_trk][TP_SMODE] == 1u) {
        /* EUCL as a ring: the steps round a circle, hits filled, the playhead a spoke; the hits and rotation in play */
        static const int8_t CS[96] = {100,100,99,98,97,95,92,90,87,83,79,75,71,66,61,56,50,44,38,32,26,20,13,7,0,-7,-13,-20,
            -26,-32,-38,-44,-50,-56,-61,-66,-71,-75,-79,-83,-87,-90,-92,-95,-97,-98,-99,-100,-100,-100,-99,-98,-97,-95,
            -92,-90,-87,-83,-79,-75,-71,-66,-61,-56,-50,-44,-38,-32,-26,-20,-13,-7,0,7,13,20,26,32,38,44,50,56,61,66,
            71,75,79,83,87,90,92,95,97,98,99,100};
        const uint8_t *p = sc.tp[cur_trk];
        uint32_t len = p[TP_ELEN], hits = playing ? eu_hits_now[cur_trk] : p[TP_EHITS], rot = playing ? eu_rot_now[cur_trk] : p[TP_EROT] % len;
        uint32_t cur = seq_cur[cur_trk], sel = 99;
        int32_t cx = 62, cy = 50, r = 40, px0 = 0, py0 = 0, fx = 0, fy = 0, hn_sel = -1;
        if (hits > len)
            hits = len;
        if (ui.hold_step >= 0)
            hn_sel = ui.hold_step;
        else
            hn_sel = (int32_t)ui.cursor % (int32_t)(hits ? hits : 1u);
        {   /* the ring in the new style: the ground, a soft band along the circle, glowing hits; the playing one white */
            int32_t gx, gy;
            d3_init();
            for (gy = 0; gy < 100; gy++)
                ground_row(gy, (uint32_t)gy);
            for (gy = cy - r - 10; gy <= cy + r + 10; gy++)
                for (gx = cx - r - 10; gx <= cx + r + 10; gx++) {
                    int32_t ddx = gx - cx, ddy = gy - cy;
                    uint32_t d2 = (uint32_t)(ddx * ddx + ddy * ddy), w;
                    if (d2 > 4096u)
                        continue;
                    w = (uint32_t)d3_tab[d2] > (uint32_t)(3 * r) ? (uint32_t)d3_tab[d2] - 3u * (uint32_t)r : 3u * (uint32_t)r - d3_tab[d2];
                    if (w < 15u)
                        light_px(gx, gy, (15u - w) * 255u / 15u * 90u / 255u, 9u, 56u, 26u);
                }
            for (k = 0; k < len; k++) {
                uint32_t a = k * 96u / len;
                int32_t x = cx + r * CS[(a + 72u) % 96u] / 100, y = cy - r * CS[a] / 100, h = eu_hit((k + len - rot % len) % len, hits, len);
                if (h >= 0 && h == hn_sel)
                    sel = k;
                if (h < 0) {
                    cv_rect(x - 1, y - 1, 2, 2, PAL0);
                    continue;
                }
                {
                    uint32_t on = sc.hn[cur_trk][h] != REST, now_on = k == cur && playing;
                    uint16_t c = now_on ? C_WHITE : on ? hit_colour((uint32_t)h, hits) : PAL3;
                    if (on)
                        glow_at(x, y, 11, c, now_on ? 255u : 150u);
                    if (k == sel)
                        for (a = 0; a < 96u; a += 3u)
                            cv_rect(x + 8 * CS[(a + 72u) % 96u] / 100, y - 8 * CS[a] / 100, 1, 1, ACC3);
                    disc_at(x, y, now_on ? 5 : 4, c);
                    if (sc.cd[cur_trk][h])         /* a condition: a dark pip */
                        cv_rect(x - 1, y - 1, 2, 2, PAL6);
                }
            }
        }
        {
            int32_t h = hn_sel >= 0 && hn_sel < 16 ? hn_sel : -1;
            int_text((int32_t)hits, t);
            text_cat(t, "/");
            { char c[4]; int_text((int32_t)len, c); text_cat(t, c); }
            cv_text(126, 8, &FONT_B, t, C_WHITE);
            {   /* DRIFT moves the hits and rotation in play away from the knobs: show what the knobs are set to */
                uint32_t sh = p[TP_EHITS] > len ? len : p[TP_EHITS], sr = p[TP_EROT] % len;
                char u[16], n[8];
                u[0] = 0;
                text_cat(u, "HITS");
                if (hits != sh) {
                    text_cat(u, " SET ");
                    int_text((int32_t)sh, n);
                    text_cat(u, n);
                }
                cv_text(126, 26, &FONT_XS, u, hits != sh ? C_HI : C_GRAY);
                int_text((int32_t)rot, t);
                cv_text(126, 46, &FONT_B, t, C_WHITE);
                u[0] = 0;
                text_cat(u, "ROTATE");
                if (rot != sr) {
                    text_cat(u, " SET ");
                    int_text((int32_t)sr, n);
                    text_cat(u, n);
                }
                cv_text(126, 64, &FONT_XS, u, rot != sr ? C_HI : C_GRAY);
            }
            if (h >= 0) {
                uint32_t d = sc.hn[cur_trk][h];
                cv_text(126, 84, &FONT_B, d == REST ? "-" : NOTE_NAME[(uint32_t)degree_note((int32_t)d, 0) % 12u], C_HI);
                cv_text(158, 86, &FONT_XS, COND_NAME[sc.cd[cur_trk][h]], C_HI);
            } else {
                cv_text(126, 90, &FONT_XS, "HOLD A KEY", C_DIM);
            }
        }
        for (k = 0; k < 4u; k++) {
            uint32_t ref = page_ref(PG_SEQ, sub, k);
            knob_label(30 + (int32_t)k * 60, ref_name(ref));
            ref_text(ref, t);
            big_value(30 + (int32_t)k * 60, t);
        }
    } else if (pg == PG_SEQ) {  /* the pattern (on every SEQ page): 16 cells, each note's name and height, the values */
        const uint8_t *p = sc.tp[cur_trk];
        uint32_t mode = p[TP_SMODE], len = mode == 1u ? p[TP_ELEN] : mode == 2u ? p[TP_SLEN] : p[TP_STEPS];
        int32_t oct = INST_OCT[p[TP_INST]] + (int32_t)p[TP_OCT] - 3;
        uint32_t cur = seq_head_cur();
        seq_drawn = cur;
        {   /* the new style: an indigo ground, active cells glow, the one playing is white */
            int32_t gy;
            for (gy = 0; gy < 100; gy++)
                ground_row(gy, (uint32_t)gy);
        }
        for (k = 0; k < 16u; k++) {
            int32_t x = 8 + (int32_t)k * 14, deg = -1, h = -1, act = 0, hh;
            uint16_t c;
            if (k >= len) {
                cv_rect(x + 5, 15, 2, 2, PAL3);
                continue;
            }
            if (mode == 1u) {
                h = eu_hit((k + len - p[TP_EROT] % len) % len, p[TP_EHITS], len);
                if (h >= 0) {
                    deg = sc.hn[cur_trk][h] == REST ? -2 : sc.hn[cur_trk][h];
                    act = deg >= 0;
                }
            } else if (mode == 2u) {
                deg = sc.sn[cur_trk][k];
                act = (int32_t)(sc.son[cur_trk] >> k & 1u);
            } else if (mo[cur_trk].have || k < mo[cur_trk].pos) {
                deg = mo[cur_trk].deg[k] == -100 ? -1 : mo[cur_trk].deg[k];
                act = deg >= 0;
            }
            c = act ? ACC2 : (mode == 1u && h >= 0) ? PAL0 : PAL5;
            if (act && deg >= 0)
                glow_at(x + 6, 16, 12, ACC2, k == cur && playing ? 230u : 110u);
            cv_rect(x, 6, 12, 20, c);
            if (k == cur && playing)                       /* the step playing: it moves the moment the sequencer steps */
                cv_rect(x, 0, 12, 4, C_WHITE);
            if ((mode == 1u && h >= 0 && h == (int32_t)ui.cursor) || (mode == 2u && k == ui.cursor))
                cv_rect(x - 1, 28, 14, 3, C_WHITE);          /* where the next note goes */
            if ((mode == 2u && sc.cd[cur_trk][k]) || (mode == 1u && h >= 0 && sc.cd[cur_trk][h]))
                cv_text(x + 6 - text_w(&FONT_T, COND_NAME[sc.cd[cur_trk][mode == 1u ? h : (int32_t)k]]) / 2, 45, &FONT_T,
                        COND_NAME[sc.cd[cur_trk][mode == 1u ? h : (int32_t)k]], C_HI);
            if (deg >= 0 || deg == -2) {
                const char *nm = deg == -2 ? "-" : NOTE_NAME[(uint32_t)degree_note(deg, oct) % 12u];
                cv_text(x + 6 - text_w(&FONT_T, nm) / 2, 33, &FONT_T, nm, act ? C_WHITE : C_DIM);
            }
            if (deg >= 0) {
                hh = (deg + 1) * 3;
                cv_rect(x + 3, 94 - hh, 6, hh, act ? ACC3 : PAL3);
            }
        }
        for (k = 0; k < 4u; k++) {
            uint32_t ref = page_ref(PG_SEQ, sub, k);
            knob_label(30 + (int32_t)k * 60, ref_name(ref));
            ref_text(ref, t);
            big_value(30 + (int32_t)k * 60, t);
        }
    } else if (pg == PG_GLO && sub == 3u) {  /* BUILD AND CPU: the biggest type, a line each: now (peak); the build at the foot */
        static const char *const RL[6] = {"SEQ", "SETUP", "VOICES", "FX", "RENDER", "TOTAL"};
        uint32_t cpu = plat_cpu_pct(), v[6], pk[6];
        if (now - ui.cpu_at > 5000u)            /* the page was not on screen: start again */
            ui.cpu_avg = (uint8_t)cpu;
        ui.cpu_at = now;
        if (cpu > ui.cpu_max)
            ui.cpu_max = (uint8_t)cpu;
        ui.cpu_avg = (uint8_t)((ui.cpu_avg * 7u + cpu + 4u) / 8u);   /* drawn about twice a second: some 4 s */
        for (k = 0; k < 5u; k++)                /* prof_*: S, B, V, F, then R, the whole render call */
        {
            if (prof_max[k] > ui.pk[k])         /* the peaks hold until K1 clears them (the engine's own peak fades in 2 s) */
                ui.pk[k] = prof_max[k];
            v[k] = prof_pct[k], pk[k] = ui.pk[k];
        }
        v[5] = cpu, pk[5] = ui.cpu_max;          /* C - R is the rest of the audio interrupt */
        for (k = 0; k < 6u; k++) {
            char c[8];
            int32_t y = (int32_t)k * 20, x;
            t[0] = 0;
            int_text((int32_t)v[k], c);
            text_cat(t, c);
            text_cat(t, " (");
            int_text((int32_t)pk[k], c);
            text_cat(t, c);
            text_cat(t, ")");
            x = 232 - text_w(&FONT_M, t);
            cv_text(8, y, &FONT_M, RL[k], k >= 4u ? C_WHITE : C_GRAY);
            cv_text(x, y, &FONT_M, t, k == 5u && cpu > 80u ? C_AMB : C_HI);
        }
        {
            char c[8];
            cv_text(8, 117, &FONT_M, APP_TAGLINE, C_WHITE);   /* the build, in the big type: what is running */
            t[0] = 0;
            if (amb_stress)
                text_cat(t, "STRESS  ");
            text_cat(t, "AVG ");
            int_text((int32_t)ui.cpu_avg, c);
            text_cat(t, c);
            cv_text(8, 141, &FONT_S, t, C_GRAY);
            {   /* the store: L what the boot's load returned (! = refused, started empty), W the last save (0 ok, -1 none yet), N saves */
                char u[8];
                t[0] = 0;
                text_cat(t, "L"); int_text(st_load_rc, u); text_cat(t, u);
                text_cat(t, st_load_bad ? "! W" : " W"); int_text(st_save_rc, u); text_cat(t, u);
                text_cat(t, " N"); int_text(st_saves, u); text_cat(t, u);
                cv_text(64, 146, &FONT_XS, t, C_GRAY);
            }
            tag_drawn = APP_TAGLINE[0] == 'v';
        }
    } else if (pg == PG_FX && sub == 1u) {
        fx_sync_draw();
    } else if (bell_page(pg)) {              /* the bell: one picture per page, drawn from the four values, big numbers under it */
        bell_draw(pg, sub);
    } else if (pg == PG_SAV && sub == 0u) {  /* the projects: four factory (locked), six of yours; K1 moves */
        for (k = 0; k < NLIST; k++) {
            int32_t y = (int32_t)k * 16;
            char nm[12], n[4] = {(char)('0' + (k + 1u) / 10u), (char)('0' + (k + 1u) % 10u), 0, 0};
            uint32_t have = k < NFACT || proj_saved(k);
            if (n[0] == '0')
                n[0] = ' ';
            proj_name(k, nm);
            if (k == ui.proj)
                cv_rect(0, y, 240, 15, C_LINE);
            if (k == am_store.cur)
                cv_rect(2, y + 3, 4, 9, sc_dirty ? C_AMB : C_HI);
            cv_text(12, y, &FONT_XS, n, C_DIM);
            cv_text(36, y, &FONT_XS, nm, have ? (k == ui.proj ? C_WHITE : C_GRAY) : C_DIM);
            if (k < NFACT)
                cv_text(232 - text_w(&FONT_XS, "LOCKED"), y, &FONT_XS, "LOCKED", C_DIM);
        }
    } else if (pg == PG_SAV) {               /* NAME: the eight letters of the project the list is on; K1 the place, K2 the letter */
        char nm[12], one[2] = {0, 0};
        uint32_t i;
        proj_name(ui.proj, nm);
        cv_text(8, 4, &FONT_XS, ui.proj < NFACT ? "FACTORY: LOCKED" : "NAME", C_GRAY);
        for (i = 0; i < NAMELEN; i++) {
            int32_t x = 8 + (int32_t)i * 28;
            one[0] = ui.proj >= NFACT && ui.proj < NLIST && am_store.name[ui.proj - NFACT][i] ? am_store.name[ui.proj - NFACT][i] : ' ';
            cv_rect(x, 40, 24, 3, i == ui.npos ? C_HI : C_LINE);
            cv_text(x + 6, 16, &FONT_B, one, i == ui.npos ? C_WHITE : C_GRAY);
        }
        cv_text(8, 60, &FONT_XS, "K1 PLACE   K2 LETTER", C_DIM);
        cv_text(8, 76, &FONT_XS, "OK SAVES THE NAME", C_DIM);
    } else if (pg == PG_HOME && sub == 0u) {   /* the scene (drawn whole, below) */
        home_scene();
    } else if (pg == PG_HOME && sub == 1u) {
        {
            int32_t gy;
            for (gy = 0; gy < 100; gy++)
                ground_row(gy, (uint32_t)gy);
        }
        for (k = 0; k < NTRK; k++) {
            int32_t y = (int32_t)k * 20 + 1, xx;
            uint32_t w = sc.tp[k][TP_LEVEL] * 100u / 100u, aud = track_audible(k);
            char n[2] = {(char)('1' + k), 0};
            if (k == cur_trk)
                cv_rect(0, y - 1, 240, 19, PAL3);
            cv_rect(4, y + 2, 3, 13, TCOL[k]);
            cv_text(12, y, &FONT_S, n, aud ? C_WHITE : PAL0);
            cv_text(26, y, &FONT_S, INST_NAME[sc.tp[k][TP_INST]], aud ? (k == cur_trk ? C_WHITE : C_GRAY) : PAL0);
            cv_rect(100, y + 6, 100, 5, PAL5);
            for (xx = 0; xx < (int32_t)w; xx++)   /* the level: teal rising to bright */
                cv_rect(100 + xx, y + 6, 1, 5, aud ? mixc(PAL0, ACC3, (uint32_t)xx) : PAL3);
            if (sc.tp[k][TP_MUTE])
                cv_text(206, y, &FONT_S, "M", ACC2);
            if (sc.tp[k][TP_SOLO])
                cv_text(218, y, &FONT_S, "S", C_WHITE);
            if (trk_active[k] && aud)
                glow_at(236, y + 8, 6, ACC3, 230u);
        }
        for (k = 0; k < 4u; k++) {
            uint32_t ref = PG_REF[PG_HOME][0][k];
            knob_label(30 + (int32_t)k * 60, ref_name(ref));
            ref_text(ref, t);
            big_value(30 + (int32_t)k * 60, t);
        }
    } else if (pg == PG_ARP && sub == 2u && cur_trk >= 3u) {   /* REVENANT is for the tonal tracks: greyed on the background ones */
        int32_t gy;
        for (gy = 0; gy < 100; gy++)
            ground_row(gy, (uint32_t)gy);
        cv_text(120 - text_w(&FONT_M, "TRACKS 1-3") / 2, 40, &FONT_M, "TRACKS 1-3", C_DIM);
        for (k = 0; k < 4u; k++)
            cv_text(30 + (int32_t)k * 60 - text_w(&FONT_XS, ref_name(page_ref(pg, sub, k))) / 2, 103, &FONT_XS, ref_name(page_ref(pg, sub, k)), C_DIM);
    } else {                                 /* the pages with no picture of their own: four glowing columns, one for each knob */
        int32_t gy;
        for (gy = 0; gy < 100; gy++)
            ground_row(gy, (uint32_t)gy);
        for (k = 0; k < 4u; k++) {
            uint32_t ref = page_ref(pg, sub, k);
            int32_t cx = 30 + (int32_t)k * 60, h = 6 + (int32_t)(ref_frac(ref) * 80u / 200u);
            int32_t yy;
            glow_at(cx, 96 - h, 12, ACC2, 70u + (uint32_t)h);
            for (yy = 0; yy < h; yy++)
                cv_rect(cx - 6, 96 - yy, 12, 1, mixc(GND_B, (ref & 0x80u) ? ACC3 : ACC2, 30u + (uint32_t)yy * 70u / (uint32_t)h));
            knob_label(cx, ref_name(ref));
            ref_text(ref, t);
            big_value(cx, t);
        }
    }
    if (ui.seq_hold) {                       /* SEQ held: what will happen, and how soon: a bar filling over the middle's foot */
        int32_t w = (int32_t)ui.seq_hold * 224 / 255;
        const char *what = sc.tp[cur_trk][TP_SMODE] == 2u ? "STEPS" : sc.tp[cur_trk][TP_SMODE] == 1u ? "HITS" : "MOTIF";
        cv_rect(0, 120, 240, 42, C_BLACK);
        cv_text(8, 124, &FONT_S, "KEEP HOLDING TO ERASE", C_WHITE);
        cv_text(8, 138, &FONT_XS, what, C_HI);
        cv_rect(8, 152, 224, 6, PAL5);
        cv_rect(8, 152, w, 6, ui.seq_hold >= 255u ? C_WHITE : ACC2);
    }
    cv_blit(0, 40);
    if (ui.mid_only)
        return;
    /* the footer: in scale mode the black keys' map (each key's label over its place on the keyboard), else the
     * six tracks, the key and scale, the modes, the load */
    if (scale_mode) {                        /* the six keys that choose (the tracks are in the header): big labels, a bar each, MIX last */
        cv_begin(240, 34, C_BLACK);
        for (k = 5; k < 11u; k++) {
            uint32_t arg, lit, a;
            const char *lbl;
            char l5[6];
            int32_t cx = 20 + (int32_t)(k - 5u) * 40, i, lw;
            uint16_t bright, dim;
            a = slot(k, &arg, &lbl, &lit);
            switch (a) {                      /* the colours say what a key is: a choice, MIX */
            case S_NONE: bright = dim = C_LINE; break;
            case S_MIX: bright = C_WHITE; dim = C_GRAY; break;
            case S_DSYNC:
                if (arg >= 2u && !sc.gp[GP_DSYNC]) { bright = dim = C_LINE; break; }   /* FREE: the note keys do nothing to the time, greyed */
                if (k < 8u) { bright = ACC2; dim = PAL0; } else { bright = RGB(176, 96, 200); dim = PAL8; }
                break;
            default:                          /* the keys sit in groups of 3, 2 and 1: teal, violet, white */
                if (k < 8u) { bright = ACC2; dim = PAL0; }
                else { bright = RGB(176, 96, 200); dim = PAL8; }
                break;
            }
            cv_rect(cx - 15, 23, 30, 9, lit ? bright : dim);
            if (a == S_NONE)
                continue;
            for (i = 0; i < 5 && lbl[i]; i++)
                l5[i] = lbl[i];
            l5[i] = 0;
            while (i > 1 && text_w(&FONT_S, l5) > 38)
                l5[--i] = 0;
            lw = text_w(&FONT_S, l5);
            cv_text(cx - lw / 2, 3, &FONT_S, l5, lit ? C_WHITE : a == S_MIX || (a == S_DSYNC && arg >= 2u && !sc.gp[GP_DSYNC]) ? C_GRAY : k < 8u ? ACC2 : RGB(176, 96, 200));
        }
        cv_blit(0, 206);
        return;
    }
    /* scale mode off: the same 34 px strip, the modes and the key and scale (the tracks, tempo and load are in the header) */
    cv_begin(240, 34, C_BLACK);
    cv_text(8, 2, &FONT_XS, playing ? "PLAY" : "STOP", playing ? C_HI : C_DIM);
    cv_text(54, 2, &FONT_XS, "SCALE", scale_mode ? C_HI : C_DIM);
    cv_text(104, 2, &FONT_XS, "LATCH", trk_latch[cur_trk] ? C_HI : C_DIM);
    t[0] = 0;
    text_cat(t, NOTE_NAME[sc.gp[GP_KEY] % 12u]);
    text_cat(t, " ");
    text_cat(t, SCALE_NAME[sc.gp[GP_SCALE]]);
    cv_text(232 - text_w(&FONT_XS, t), 2, &FONT_XS, t, C_HI);
    cv_text(8, 18, &FONT_XS, "KEYS ARE CHROMATIC. SEL: SCALE", C_DIM);
    cv_blit(0, 206);
}

