/* QR code encoder, byte mode, error correction L, versions 1 to 14 (up to 458 bytes). Part of app.c's unity build.
 * qr_encode() fills qr_m (one bit a module, row by row) and returns the side in modules, or 0 when the data is too long.
 * Small on purpose: no allocation, the tables are the standard's, the algorithm is the usual one (mask chosen by the penalty rules). */
#define QR_MAXV 14
#define QR_MAXN (17 + 4 * QR_MAXV)                  /* 73 */
#define QR_MAXCW 581
static uint8_t qr_m[(QR_MAXN * QR_MAXN + 7) / 8];   /* the modules */
static uint8_t qr_f[(QR_MAXN * QR_MAXN + 7) / 8];   /* which are function modules (not data) */
static uint32_t qr_n;                               /* the side */
static const uint8_t QR_BLK[QR_MAXV + 1] = {0, 1, 1, 1, 1, 1, 2, 2, 2, 2, 4, 4, 4, 4, 4};
static const uint8_t QR_ECC[QR_MAXV + 1] = {0, 7, 10, 15, 20, 26, 18, 20, 24, 30, 18, 20, 24, 26, 30};

static uint32_t qr_get(const uint8_t *a, uint32_t x, uint32_t y) { uint32_t i = y * qr_n + x; return (a[i >> 3] >> (i & 7)) & 1u; }
static void qr_set(uint8_t *a, uint32_t x, uint32_t y, uint32_t v)
{
    uint32_t i = y * qr_n + x;
    if (v) a[i >> 3] |= (uint8_t)(1u << (i & 7)); else a[i >> 3] &= (uint8_t)~(1u << (i & 7));
}
static void qr_fn(uint32_t x, uint32_t y, uint32_t v) { qr_set(qr_m, x, y, v); qr_set(qr_f, x, y, 1); }
static uint32_t qr_raw(uint32_t v)                  /* data modules incl. error correction, in bytes */
{
    uint32_t r = (16u * v + 128u) * v + 64u, na;
    if (v >= 2u) { na = v / 7u + 2u; r -= (25u * na - 10u) * na - 55u; if (v >= 7u) r -= 36u; }
    return r / 8u;
}
static uint32_t qr_dcw(uint32_t v) { return qr_raw(v) - (uint32_t)QR_ECC[v] * QR_BLK[v]; }
static uint8_t qr_mul(uint8_t a, uint8_t b)         /* GF(256), polynomial 0x11D */
{
    uint32_t r = 0, i;
    for (i = 0; i < 8u; i++) { r = (r << 1) ^ ((r >> 7) * 0x11Du); r ^= ((b >> (7u - i)) & 1u) * a; }
    return (uint8_t)r;
}
static void qr_rs(const uint8_t *d, uint32_t n, uint32_t ne, uint8_t *out)   /* the ne error-correction bytes of d[0..n) */
{
    uint8_t g[30], root = 1;
    uint32_t i, j;
    for (i = 0; i < ne; i++) { g[i] = 0; out[i] = 0; }
    g[ne - 1] = 1;
    for (i = 0; i < ne; i++) {
        for (j = 0; j < ne; j++) { g[j] = qr_mul(g[j], root); if (j + 1 < ne) g[j] ^= g[j + 1]; }
        root = qr_mul(root, 2);
    }
    for (i = 0; i < n; i++) {
        uint8_t f = d[i] ^ out[0];
        for (j = 0; j + 1 < ne; j++) out[j] = out[j + 1];
        out[ne - 1] = 0;
        for (j = 0; j < ne; j++) out[j] ^= qr_mul(g[j], f);
    }
}
static void qr_finder(int32_t cx, int32_t cy)
{
    int32_t dx, dy;
    for (dy = -4; dy <= 4; dy++)
        for (dx = -4; dx <= 4; dx++) {
            int32_t ax = dx < 0 ? -dx : dx, ay = dy < 0 ? -dy : dy, d = ax > ay ? ax : ay, x = cx + dx, y = cy + dy;
            if (x >= 0 && y >= 0 && x < (int32_t)qr_n && y < (int32_t)qr_n)
                qr_fn((uint32_t)x, (uint32_t)y, d != 2 && d != 4);
        }
}
static void qr_align(int32_t cx, int32_t cy)
{
    int32_t dx, dy;
    for (dy = -2; dy <= 2; dy++)
        for (dx = -2; dx <= 2; dx++) {
            int32_t ax = dx < 0 ? -dx : dx, ay = dy < 0 ? -dy : dy;
            qr_fn((uint32_t)(cx + dx), (uint32_t)(cy + dy), (ax > ay ? ax : ay) != 1);
        }
}
static void qr_format(uint32_t mask)
{
    uint32_t data = (1u << 3) | mask, rem = data, i, bits, n = qr_n;
    for (i = 0; i < 10u; i++) rem = (rem << 1) ^ ((rem >> 9) * 0x537u);
    bits = ((data << 10) | rem) ^ 0x5412u;
    for (i = 0; i <= 5u; i++) qr_fn(8, i, (bits >> i) & 1u);
    qr_fn(8, 7, (bits >> 6) & 1u); qr_fn(8, 8, (bits >> 7) & 1u); qr_fn(7, 8, (bits >> 8) & 1u);
    for (i = 9; i < 15u; i++) qr_fn(14u - i, 8, (bits >> i) & 1u);
    for (i = 0; i < 8u; i++) qr_fn(n - 1u - i, 8, (bits >> i) & 1u);
    for (i = 8; i < 15u; i++) qr_fn(8, n - 15u + i, (bits >> i) & 1u);
    qr_fn(8, n - 8u, 1);
}
static uint32_t qr_maskbit(uint32_t m, uint32_t x, uint32_t y)
{
    switch (m) {
    case 0: return (x + y) % 2u == 0;
    case 1: return y % 2u == 0;
    case 2: return x % 3u == 0;
    case 3: return (x + y) % 3u == 0;
    case 4: return (x / 3u + y / 2u) % 2u == 0;
    case 5: return x * y % 2u + x * y % 3u == 0;
    case 6: return (x * y % 2u + x * y % 3u) % 2u == 0;
    default: return ((x + y) % 2u + x * y % 3u) % 2u == 0;
    }
}
static void qr_apply(uint32_t m)                    /* flips the data modules (twice undoes it) */
{
    uint32_t x, y;
    for (y = 0; y < qr_n; y++)
        for (x = 0; x < qr_n; x++)
            if (!qr_get(qr_f, x, y) && qr_maskbit(m, x, y))
                qr_set(qr_m, x, y, !qr_get(qr_m, x, y));
}
static uint32_t qr_penalty(void)
{
    uint32_t x, y, p = 0, dark = 0, n = qr_n, pass;
    for (pass = 0; pass < 2u; pass++)               /* rows, then columns: runs of 5 or more, and the 1:1:3:1:1 pattern */
        for (y = 0; y < n; y++) {
            uint32_t run = 0, last = 2, win = 0;
            for (x = 0; x < n; x++) {
                uint32_t c = pass ? qr_get(qr_m, y, x) : qr_get(qr_m, x, y);
                if (c == last) { run++; if (run == 5u) p += 3u; else if (run > 5u) p += 1u; } else { run = 1; last = c; }
                win = ((win << 1) | c) & 0x7FFu;
                if (x >= 10u && (win == 0x05Du || win == 0x5D0u)) p += 40u;
            }
        }
    for (y = 0; y + 1 < n; y++)
        for (x = 0; x + 1 < n; x++) {
            uint32_t c = qr_get(qr_m, x, y);
            if (c == qr_get(qr_m, x + 1, y) && c == qr_get(qr_m, x, y + 1) && c == qr_get(qr_m, x + 1, y + 1)) p += 3u;
        }
    for (y = 0; y < n; y++)
        for (x = 0; x < n; x++)
            dark += qr_get(qr_m, x, y);
    {
        uint32_t tot = n * n, d = dark * 20u > tot * 10u ? dark * 20u - tot * 10u : tot * 10u - dark * 20u, k = (d + tot - 1u) / tot;
        p += (k ? k - 1u : 0u) * 10u;
    }
    return p;
}
static uint32_t qr_encode(const uint8_t *data, uint32_t len)
{
    static uint8_t cw[QR_MAXCW], all[QR_MAXCW];
    uint32_t v, i, j, b, nb, ne, dc, raw, bits = 0, n, x, y, best = 0, bestp = 0xFFFFFFFFu, m;
    for (v = 1; v <= QR_MAXV; v++) {                /* the smallest version that holds it */
        uint32_t cap = (qr_dcw(v) * 8u - (v < 10u ? 12u : 20u)) / 8u;
        if (len <= cap)
            break;
    }
    if (v > QR_MAXV)
        return 0;
    n = 17u + 4u * v;
    qr_n = n;
    dc = qr_dcw(v); raw = qr_raw(v); nb = QR_BLK[v]; ne = QR_ECC[v];
    for (i = 0; i < raw; i++) cw[i] = 0;
#define QRB(val, cnt) do { for (j = (cnt); j > 0; j--) { cw[bits >> 3] |= (uint8_t)((((val) >> (j - 1u)) & 1u) << (7u - (bits & 7u))); bits++; } } while (0)
    QRB(4u, 4u);                                    /* byte mode */
    QRB(len, v < 10u ? 8u : 16u);
    for (i = 0; i < len; i++) QRB((uint32_t)data[i], 8u);
    for (j = 0; j < 4u && bits < dc * 8u; j++) bits++;          /* the terminator */
    bits = (bits + 7u) & ~7u;
    for (i = bits / 8u, j = 0; i < dc; i++, j++) cw[i] = j & 1u ? 0x11 : 0xEC;
    {   /* the blocks, their error correction, interleaved */
        uint32_t nshort = nb - raw % nb, shortlen = raw / nb, off = 0, o = 0;
        uint8_t ecc[QR_BLK[QR_MAXV] * 0 + 30];
        static uint8_t eccall[4][30];
        uint32_t bo[5], bl[5];
        for (b = 0; b < nb; b++) {
            uint32_t dl = shortlen - ne + (b < nshort ? 0u : 1u);
            bo[b] = off; bl[b] = dl;
            qr_rs(cw + off, dl, ne, ecc);
            for (j = 0; j < ne; j++) eccall[b][j] = ecc[j];
            off += dl;
        }
        for (i = 0; i < shortlen - ne + 1u; i++)
            for (b = 0; b < nb; b++)
                if (i < bl[b]) all[o++] = cw[bo[b] + i];
        for (i = 0; i < ne; i++)
            for (b = 0; b < nb; b++)
                all[o++] = eccall[b][i];
    }
    for (i = 0; i < (n * n + 7u) / 8u; i++) { qr_m[i] = 0; qr_f[i] = 0; }
    for (i = 0; i < n; i++) { qr_fn(6, i, (i & 1u) == 0u); qr_fn(i, 6, (i & 1u) == 0u); }
    qr_finder(3, 3); qr_finder((int32_t)n - 4, 3); qr_finder(3, (int32_t)n - 4);
    if (v >= 2u) {
        uint32_t na = v / 7u + 2u, step = (v * 8u + na * 3u + 5u) / (na * 4u - 4u) * 2u, pos[7];
        pos[0] = 6;
        for (i = na - 1u; i >= 1u; i--) pos[i] = n - 7u - (na - 1u - i) * step;
        for (i = 0; i < na; i++)
            for (j = 0; j < na; j++)
                if (!((i == 0u && j == 0u) || (i == 0u && j == na - 1u) || (i == na - 1u && j == 0u)))
                    qr_align((int32_t)pos[i], (int32_t)pos[j]);
    }
    qr_format(0);                                   /* reserve the format modules (rewritten below) */
    if (v >= 7u) {
        uint32_t rem = v, vb;
        for (i = 0; i < 12u; i++) rem = (rem << 1) ^ ((rem >> 11) * 0x1F25u);
        vb = (v << 12) | rem;
        for (i = 0; i < 18u; i++) { uint32_t a = n - 11u + i % 3u, c = i / 3u; qr_fn(a, c, (vb >> i) & 1u); qr_fn(c, a, (vb >> i) & 1u); }
    }
    {   /* the data, up the pairs of columns in a zigzag */
        uint32_t k = 0, right, vert, jj;
        for (right = n - 1u; right >= 1u; right -= 2u) {
            if (right == 6u) right = 5u;
            for (vert = 0; vert < n; vert++)
                for (jj = 0; jj < 2u; jj++) {
                    uint32_t xx = right - jj, up = ((right + 1u) & 2u) == 0u, yy = up ? n - 1u - vert : vert;
                    if (!qr_get(qr_f, xx, yy) && k < raw * 8u) {
                        qr_set(qr_m, xx, yy, (all[k >> 3] >> (7u - (k & 7u))) & 1u);
                        k++;
                    }
                }
            if (right == 1u) break;
        }
    }
    for (m = 0; m < 8u; m++) {                      /* the mask with the lowest penalty */
        uint32_t pen;
        qr_apply(m); qr_format(m);
        pen = qr_penalty();
        if (pen < bestp) { bestp = pen; best = m; }
        qr_apply(m);
    }
    qr_apply(best); qr_format(best);
    (void)x; (void)y;
    return n;
}

/* ---- the scene as a QR payload (a developer's tool: so a scene can be sent to us as a picture) ----
 * byte 0: 0xAB, the payload's version; bytes 1-4: the store's magic (the layout); bytes 5-6: the scene's size; then a raw
 * deflate stream (fixed Huffman, what zlib.decompress(data, -15) reads) of the scene's bytes followed by the build text. */
static uint8_t dz_o[QR_MAXCW + 64];
static uint32_t dz_bit;
static void dz_put(uint32_t v, uint32_t n)         /* n bits, least significant first */
{
    uint32_t i;
    for (i = 0; i < n; i++) {
        if (dz_bit >> 3 >= sizeof dz_o - 1u)
            return;
        if (v >> i & 1u) dz_o[dz_bit >> 3] |= (uint8_t)(1u << (dz_bit & 7u));
        dz_bit++;
    }
}
static void dz_huff(uint32_t code, uint32_t n)      /* a Huffman code: most significant bit first */
{
    uint32_t i;
    for (i = n; i > 0; i--)
        dz_put(code >> (i - 1u) & 1u, 1);
}
static void dz_sym(uint32_t s)
{
    if (s < 144u) dz_huff(0x30u + s, 8);
    else if (s < 256u) dz_huff(0x190u + s - 144u, 9);
    else if (s < 280u) dz_huff(s - 256u, 7);
    else dz_huff(0xC0u + s - 280u, 8);
}
static uint32_t qr_deflate(const uint8_t *in, uint32_t n)   /* returns the bytes written to dz_o */
{
    static const uint16_t LB[29] = {3,4,5,6,7,8,9,10,11,13,15,17,19,23,27,31,35,43,51,59,67,83,99,115,131,163,195,227,258};
    static const uint8_t LE[29] = {0,0,0,0,0,0,0,0,1,1,1,1,2,2,2,2,3,3,3,3,4,4,4,4,5,5,5,5,0};
    static const uint16_t DB[30] = {1,2,3,4,5,7,9,13,17,25,33,49,65,97,129,193,257,385,513,769,1025,1537,2049,3073,4097,6145,8193,12289,16385,24577};
    static const uint8_t DE[30] = {0,0,0,0,1,1,2,2,3,3,4,4,5,5,6,6,7,7,8,8,9,9,10,10,11,11,12,12,13,13};
    uint32_t i = 0, k;
    for (k = 0; k < sizeof dz_o; k++) dz_o[k] = 0;
    dz_bit = 0;
    dz_put(1, 1); dz_put(1, 2);                     /* the last block, fixed Huffman */
    while (i < n) {
        uint32_t bl = 0, bd = 0, j, l;
        for (j = 0; j < i; j++) {                   /* the longest earlier match */
            for (l = 0; l < 258u && i + l < n && in[j + l] == in[i + l]; l++) {}
            if (l > bl) { bl = l; bd = i - j; }
        }
        if (bl >= 3u) {
            uint32_t c = 28, d = 29;
            while (LB[c] > bl) c--;
            while (DB[d] > bd) d--;
            dz_sym(257u + c);
            dz_put(bl - LB[c], LE[c]);
            dz_huff(d, 5);
            dz_put(bd - DB[d], DE[d]);
            i += bl;
        } else {
            dz_sym(in[i++]);
        }
    }
    dz_sym(256);
    return (dz_bit + 7u) / 8u;
}
static uint32_t qr_payload_n;                       /* 0 until built; QR_TOOBIG when the scene did not fit */
#define QR_TOOBIG 0xFFFFu
static uint32_t qr_build(void)                      /* encodes the current scene; returns the side, 0 if it does not fit */
{
    static uint8_t raw[sizeof(scene_t) + 40], pl[QR_MAXCW + 16];
    uint32_t i, n = 0, z, side;
    const char *tag = APP_TAGLINE;
    const uint8_t *sp = (const uint8_t *)&sc;
    for (i = 0; i < sizeof(scene_t); i++) raw[n++] = sp[i];
    for (i = 0; tag[i] && i < 30u; i++) raw[n++] = (uint8_t)tag[i];
    z = qr_deflate(raw, n);
    pl[0] = 0xAB;
    pl[1] = (uint8_t)STORE_MAGIC; pl[2] = (uint8_t)(STORE_MAGIC >> 8); pl[3] = (uint8_t)(STORE_MAGIC >> 16); pl[4] = (uint8_t)(STORE_MAGIC >> 24);
    pl[5] = (uint8_t)sizeof(scene_t); pl[6] = (uint8_t)(sizeof(scene_t) >> 8);
    if (z + 7u > QR_MAXCW || z + 7u > 458u) { qr_payload_n = QR_TOOBIG; return 0; }
    for (i = 0; i < z; i++) pl[7u + i] = dz_o[i];
    qr_payload_n = z + 7u;
    side = qr_encode(pl, qr_payload_n);
    if (!side)
        qr_payload_n = QR_TOOBIG;
    return side;
}
