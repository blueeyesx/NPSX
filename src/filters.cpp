#include "filters.h"
#include <string.h>
#include <stdlib.h>
#include <math.h>

typedef unsigned int   u32;
typedef unsigned char  u8;
typedef unsigned short u16;

static const char* const NAMES[FLT_COUNT] = {
    "None", "Nearest-neighbor", "Scanlines", "Scanlines Vivid", "Vivid",
    "Super 2xSaI", "Scale2x", "Scale3x", "HQ2X", "HQ4X",
    "xBRZ 2x", "xBRZ 3x", "Grayscale", "FXAA"
};

const char* fltName(int f) { return (f >= 0 && f < FLT_COUNT) ? NAMES[f] : "?"; }

bool fltSmooth(int e) {
    return e == FLT_SCALE2X || e == FLT_SCALE3X || e == FLT_HQ2X || e == FLT_HQ4X ||
           e == FLT_XBRZ2X || e == FLT_XBRZ3X || e == FLT_SAI2X;
}

static const long MAX_OUT_PIXELS = 1300000L;    // batas piksel keluaran (320x240 x4 = 1.23 juta)

int fltPlan(int f, int sw, int sh, int tw, int th, int* ow, int* oh) {
    *ow = sw; *oh = sh;
    if (sw < 4 || sh < 4) return FLT_NONE;
    int s = 1;
    switch (f) {
    case FLT_NONE: case FLT_NEAREST: return f;
    case FLT_SCALE2X: case FLT_HQ2X: case FLT_XBRZ2X: case FLT_SAI2X: s = 2; break;
    case FLT_SCALE3X: case FLT_XBRZ3X: s = 3; break;
    case FLT_HQ4X: s = 4; break;
    case FLT_FXAA:
        if (tw < 8 || th < 8 || (long)tw * th > 700000L) return FLT_NONE;
        *ow = tw; *oh = th; return f;
    case FLT_SCANLINES: case FLT_SCANLINES_VIVID:
        if (sh <= 288) *oh = sh * 2;
        return f;
    case FLT_GRAY: case FLT_VIVID: return f;
    default: return FLT_NONE;
    }
    // turunkan skala bila terlalu besar
    int eff = f;
    while ((long)sw * s * sh * s > MAX_OUT_PIXELS && s > 2) {
        s = 2;
        if (eff == FLT_SCALE3X) eff = FLT_SCALE2X;
        else if (eff == FLT_XBRZ3X) eff = FLT_XBRZ2X;
        else if (eff == FLT_HQ4X) eff = FLT_HQ2X;
    }
    if ((long)sw * s * sh * s > MAX_OUT_PIXELS) return FLT_NONE;
    *ow = sw * s; *oh = sh * s;
    return eff;
}

// ---------------------------------------------------------------- util warna
static inline u32 mix2(u32 a, u32 b) {
    return ((a & 0xFEFEFEFEu) >> 1) + ((b & 0xFEFEFEFEu) >> 1) + (a & b & 0x01010101u);
}
static inline u32 mix4(u32 a, u32 b, u32 c, u32 d) {
    return ((a & 0xFCFCFCFCu) >> 2) + ((b & 0xFCFCFCFCu) >> 2) + ((c & 0xFCFCFCFCu) >> 2) + ((d & 0xFCFCFCFCu) >> 2)
         + ((((a & 0x03030303u) + (b & 0x03030303u) + (c & 0x03030303u) + (d & 0x03030303u)) >> 2) & 0x03030303u);
}
// (a*wa + b*wb) / 2^sh per kanal; wa+wb = 1<<sh
static inline u32 wmix(u32 a, u32 b, int wa, int wb, int sh) {
    u32 r = ((((a >> 16) & 255) * wa + ((b >> 16) & 255) * wb) >> sh);
    u32 g = ((((a >> 8) & 255) * wa + ((b >> 8) & 255) * wb) >> sh);
    u32 l = (((a & 255) * wa + (b & 255) * wb) >> sh);
    return 0xFF000000u | (r << 16) | (g << 8) | l;
}
// back = (front*M + back*(N-M)) / N per kanal (alphaGrad xBRZ)
static inline void agrad(u32* back, u32 front, int M, int N) {
    u32 b = *back;
    u32 r = ((((front >> 16) & 255) * M + ((b >> 16) & 255) * (N - M)) / N);
    u32 g = ((((front >> 8) & 255) * M + ((b >> 8) & 255) * (N - M)) / N);
    u32 l = (((front & 255) * M + (b & 255) * (N - M)) / N);
    *back = 0xFF000000u | (r << 16) | (g << 8) | l;
}

// ---------------------------------------------------------------- salinan sumber ber-padding 2 piksel
static u32* g_pad = 0; static long g_padCap = 0;

static const u32* padSrc(const u32* s, int ss, int w, int h, int* pstride) {
    int pw = w + 4, ph = h + 4;
    long need = (long)pw * ph;
    if (need > g_padCap) {
        free(g_pad);
        g_pad = (u32*)malloc(need * sizeof(u32));
        g_padCap = g_pad ? need : 0;
        if (!g_pad) return 0;
    }
    for (int y = -2; y < h + 2; ++y) {
        int sy = y < 0 ? 0 : (y >= h ? h - 1 : y);
        const u32* row = s + (long)sy * ss;
        u32* o = g_pad + (long)(y + 2) * pw;
        o[0] = o[1] = row[0];
        memcpy(o + 2, row, (size_t)w * sizeof(u32));
        o[w + 2] = o[w + 3] = row[w - 1];
    }
    *pstride = pw;
    return g_pad + 2 * (long)pw + 2;
}

// ---------------------------------------------------------------- Scale2x / Scale3x (AdvanceMAME)
static void scale2x(const u32* p, int ps, int w, int h, u32* d, int ds) {
    for (int y = 0; y < h; ++y) {
        const u32* q = p + (long)y * ps;
        u32* d0 = d + (long)(2 * y) * ds;
        u32* d1 = d0 + ds;
        for (int x = 0; x < w; ++x) {
            u32 B = q[x - ps], H = q[x + ps], D = q[x - 1], F = q[x + 1], E = q[x];
            if (B != H && D != F) {
                d0[2 * x]     = (D == B) ? D : E;
                d0[2 * x + 1] = (B == F) ? F : E;
                d1[2 * x]     = (D == H) ? D : E;
                d1[2 * x + 1] = (H == F) ? F : E;
            } else {
                d0[2 * x] = d0[2 * x + 1] = d1[2 * x] = d1[2 * x + 1] = E;
            }
        }
    }
}

static void scale3x(const u32* p, int ps, int w, int h, u32* d, int ds) {
    for (int y = 0; y < h; ++y) {
        const u32* q = p + (long)y * ps;
        u32* d0 = d + (long)(3 * y) * ds;
        u32* d1 = d0 + ds;
        u32* d2 = d1 + ds;
        for (int x = 0; x < w; ++x) {
            u32 A = q[x - ps - 1], B = q[x - ps], C = q[x - ps + 1];
            u32 D = q[x - 1],      E = q[x],      F = q[x + 1];
            u32 G = q[x + ps - 1], H = q[x + ps], I = q[x + ps + 1];
            u32* o0 = d0 + 3 * x; u32* o1 = d1 + 3 * x; u32* o2 = d2 + 3 * x;
            if (B != H && D != F) {
                o0[0] = D == B ? D : E;
                o0[1] = ((D == B && E != C) || (B == F && E != A)) ? B : E;
                o0[2] = B == F ? F : E;
                o1[0] = ((D == B && E != G) || (D == H && E != A)) ? D : E;
                o1[1] = E;
                o1[2] = ((B == F && E != I) || (H == F && E != C)) ? F : E;
                o2[0] = D == H ? D : E;
                o2[1] = ((D == H && E != I) || (H == F && E != G)) ? H : E;
                o2[2] = H == F ? F : E;
            } else {
                o0[0] = o0[1] = o0[2] = o1[0] = o1[1] = o1[2] = o2[0] = o2[1] = o2[2] = E;
            }
        }
    }
}

// ---------------------------------------------------------------- Super 2xSaI (Kreed)
static inline int saiResult(u32 A, u32 B, u32 C, u32 D) {
    int x = 0, y = 0, r = 0;
    if (A == C) x += 1; else if (B == C) y += 1;
    if (A == D) x += 1; else if (B == D) y += 1;
    if (x <= 1) r += 1;
    if (y <= 1) r -= 1;
    return r;
}

static void super2xsai(const u32* p, int ps, int w, int h, u32* d, int ds) {
    for (int y = 0; y < h; ++y) {
        const u32* q = p + (long)y * ps;
        u32* d0 = d + (long)(2 * y) * ds;
        u32* d1 = d0 + ds;
        for (int x = 0; x < w; ++x) {
            const u32* b = q + x;
            // peta piksel:  B0 B1 B2 B3 / c4 c5 c6 S2 / c1 c2 c3 S1 / A0 A1 A2 A3
            u32 B0 = b[-ps - 1], B1 = b[-ps], B2 = b[-ps + 1], B3 = b[-ps + 2];
            u32 c4 = b[-1],      c5 = b[0],   c6 = b[1],       S2 = b[2];
            u32 c1 = b[ps - 1],  c2 = b[ps],  c3 = b[ps + 1],  S1 = b[ps + 2];
            u32 A0 = b[2 * ps - 1], A1 = b[2 * ps], A2 = b[2 * ps + 1], A3 = b[2 * ps + 2];
            u32 p1a, p1b, p2a, p2b;

            if (c2 == c6 && c5 != c3) {
                p2b = p1b = c2;
            } else if (c5 == c3 && c2 != c6) {
                p2b = p1b = c5;
            } else if (c5 == c3 && c2 == c6) {
                int r = 0;
                r += saiResult(c6, c5, c1, A1);
                r += saiResult(c6, c5, c4, B1);
                r += saiResult(c6, c5, A2, S1);
                r += saiResult(c6, c5, B2, S2);
                if (r > 0) p2b = p1b = c6;
                else if (r < 0) p2b = p1b = c5;
                else p2b = p1b = mix2(c5, c6);
            } else {
                if (c6 == c3 && c3 == A1 && c2 != A2 && c3 != A0)
                    p2b = mix4(c3, c3, c3, c2);
                else if (c5 == c2 && c2 == A2 && A1 != c3 && c2 != A3)
                    p2b = mix4(c2, c2, c2, c3);
                else
                    p2b = mix2(c2, c3);

                if (c6 == c3 && c6 == B1 && c5 != B2 && c6 != B0)
                    p1b = mix4(c6, c6, c6, c5);
                else if (c5 == c2 && c5 == B2 && B1 != c6 && c5 != B3)
                    p1b = mix4(c5, c5, c5, c6);
                else
                    p1b = mix2(c5, c6);
            }

            if (c5 == c3 && c2 != c6 && c4 == c5 && c5 != A2)
                p2a = mix2(c2, c5);
            else if (c5 == c1 && c6 == c5 && c4 != c2 && c5 != A0)
                p2a = mix2(c2, c5);
            else
                p2a = c2;

            if (c2 == c6 && c5 != c3 && c1 == c2 && c2 != B2)
                p1a = mix2(c2, c5);
            else if (c4 == c2 && c3 == c2 && c1 != c5 && c2 != B0)
                p1a = mix2(c2, c5);
            else
                p1a = c5;

            d0[2 * x] = p1a; d0[2 * x + 1] = p1b;
            d1[2 * x] = p2a; d1[2 * x + 1] = p2b;
        }
    }
}

// ---------------------------------------------------------------- xBRZ 2x / 3x
static u16 g_sq[8192]; static bool g_sqInit = false;

static void initTables() {
    if (g_sqInit) return;
    for (int i = 0; i < 8192; ++i) g_sq[i] = (u16)(sqrt((double)i * 16.0 + 8.0) + 0.5);
    g_sqInit = true;
}

// jarak warna YCbCr (BT.709) mirip xBRZ, versi bilangan bulat
static inline int cdist(u32 a, u32 b) {
    if (a == b) return 0;
    int dr = (int)((a >> 16) & 255) - (int)((b >> 16) & 255);
    int dg = (int)((a >> 8) & 255)  - (int)((b >> 8) & 255);
    int db = (int)(a & 255)         - (int)(b & 255);
    int y  = (54 * dr + 183 * dg + 19 * db) >> 8;
    int cb = ((db - y) * 138) >> 8;
    int cr = ((dr - y) * 163) >> 8;
    return g_sq[(y * y + cb * cb + cr * cr) >> 4];
}
static inline bool ceq(u32 a, u32 b) { return cdist(a, b) < 30; }   // equalColorTolerance = 30

enum { BL_NONE = 0, BL_NORMAL = 1, BL_DOM = 2 };

static const int KROT[4][9] = {
    { 0, 1, 2, 3, 4, 5, 6, 7, 8 },
    { 6, 3, 0, 7, 4, 1, 8, 5, 2 },
    { 8, 7, 6, 5, 4, 3, 2, 1, 0 },
    { 2, 5, 8, 1, 4, 7, 0, 3, 6 }
};

// posisi keluaran setelah rotasi (I = baris, J = kolom)
static inline u32* oref(u32* blk, int ds, int N, int rot, int I, int J) {
    for (int r = 0; r < rot; ++r) { int t = N - 1 - J; J = I; I = t; }
    return blk + (long)I * ds + J;
}

static void xbrzBlend(u32* blk, int ds, int N, int rot, int kind, u32 col) {
    #define R(i, j) oref(blk, ds, N, rot, i, j)
    if (N == 2) {
        switch (kind) {
        case 0: agrad(R(1, 0), col, 1, 4); agrad(R(1, 1), col, 3, 4); break;                     // shallow
        case 1: agrad(R(0, 1), col, 1, 4); agrad(R(1, 1), col, 3, 4); break;                     // steep
        case 2: agrad(R(1, 0), col, 1, 4); agrad(R(0, 1), col, 1, 4); agrad(R(1, 1), col, 5, 6); break; // steep+shallow
        case 3: agrad(R(1, 1), col, 1, 2); break;                                                // diagonal
        default: agrad(R(1, 1), col, 21, 100); break;                                            // corner
        }
    } else {
        switch (kind) {
        case 0: agrad(R(2, 0), col, 1, 4); agrad(R(1, 2), col, 1, 4); agrad(R(2, 1), col, 3, 4); *R(2, 2) = col; break;
        case 1: agrad(R(0, 2), col, 1, 4); agrad(R(2, 1), col, 1, 4); agrad(R(1, 2), col, 3, 4); *R(2, 2) = col; break;
        case 2: agrad(R(2, 0), col, 1, 4); agrad(R(0, 2), col, 1, 4); agrad(R(2, 1), col, 3, 4);
                agrad(R(1, 2), col, 3, 4); *R(2, 2) = col; break;
        case 3: agrad(R(1, 2), col, 1, 8); agrad(R(2, 1), col, 1, 8); agrad(R(2, 2), col, 7, 8); break;
        default: agrad(R(2, 2), col, 45, 100); break;
        }
    }
    #undef R
}

static u8* g_blend = 0; static long g_blendCap = 0;

static void xbrz(const u32* p, int ps, int w, int h, u32* d, int ds, int N) {
    initTables();
    long cnt = (long)w * h;
    if (cnt > g_blendCap) {
        free(g_blend); g_blend = (u8*)malloc(cnt); g_blendCap = g_blend ? cnt : 0;
        if (!g_blend) return;
    }
    memset(g_blend, 0, (size_t)cnt);

    // 1) klasifikasi sudut: titik pertemuan 4 piksel f,g,j,k
    for (int y = -1; y < h; ++y) {
        for (int x = -1; x < w; ++x) {
            const u32* q = p + (long)y * ps + x;
            u32 f = q[0], g = q[1], j = q[ps], k = q[ps + 1];
            if ((f == g && j == k) || (f == j && g == k)) continue;
            u32 b = q[-ps], c = q[-ps + 1], e = q[-1], hh = q[2], i = q[ps - 1], l = q[ps + 2];
            u32 n = q[2 * ps], o = q[2 * ps + 1];
            int jg = cdist(i, f) + cdist(f, c) + cdist(n, k) + cdist(k, hh) + 4 * cdist(j, g);
            int fk = cdist(e, j) + cdist(j, o) + cdist(b, g) + cdist(g, l) + 4 * cdist(f, k);
            int bf = 0, bg = 0, bj = 0, bk = 0;
            if (jg < fk) {
                bool dom = 36 * jg < 10 * fk;                 // dominantDirectionThreshold = 3.6
                if (f != g && f != j) bf = dom ? BL_DOM : BL_NORMAL;
                if (k != j && k != g) bk = dom ? BL_DOM : BL_NORMAL;
            } else if (fk < jg) {
                bool dom = 36 * fk < 10 * jg;
                if (j != f && j != k) bj = dom ? BL_DOM : BL_NORMAL;
                if (g != f && g != k) bg = dom ? BL_DOM : BL_NORMAL;
            } else continue;
            // bit: 0-1 kiri-atas, 2-3 kanan-atas, 4-5 kanan-bawah, 6-7 kiri-bawah
            if (y >= 0 && x >= 0)          g_blend[(long)y * w + x]           |= (u8)(bf << 4);
            if (y >= 0 && x + 1 < w)       g_blend[(long)y * w + x + 1]       |= (u8)(bg << 6);
            if (y + 1 < h && x >= 0)       g_blend[(long)(y + 1) * w + x]     |= (u8)(bj << 2);
            if (y + 1 < h && x + 1 < w)    g_blend[(long)(y + 1) * w + x + 1] |= (u8)(bk);
        }
    }

    // 2) skala tiap piksel
    for (int y = 0; y < h; ++y) {
        const u32* q = p + (long)y * ps;
        for (int x = 0; x < w; ++x) {
            const u32* t = q + x;
            u32 E = t[0];
            u32* blk = d + (long)(N * y) * ds + N * x;
            for (int r = 0; r < N; ++r) { u32* row = blk + (long)r * ds; for (int c = 0; c < N; ++c) row[c] = E; }
            int bi = g_blend[(long)y * w + x];
            if (!bi) continue;
            u32 K[9] = { t[-ps - 1], t[-ps], t[-ps + 1], t[-1], t[0], t[1], t[ps - 1], t[ps], t[ps + 1] };
            for (int rot = 0; rot < 4; ++rot) {
                int bl = ((bi << (2 * rot)) | (bi >> (8 - 2 * rot))) & 0xFF;
                int BR = (bl >> 4) & 3;
                if (BR < BL_NORMAL) continue;
                int TR = (bl >> 2) & 3, BLf = (bl >> 6) & 3;
                const int* m = KROT[rot];
                u32 a = K[m[0]], b = K[m[1]], c = K[m[2]], dd = K[m[3]], e = K[m[4]];
                u32 f = K[m[5]], g = K[m[6]], hh = K[m[7]], i = K[m[8]];
                (void)a;
                bool doLine;
                if (BR >= BL_DOM) doLine = true;
                else if (TR != BL_NONE && !ceq(e, g)) doLine = false;
                else if (BLf != BL_NONE && !ceq(e, c)) doLine = false;
                else if (!ceq(e, i) && ceq(g, hh) && ceq(hh, i) && ceq(i, f) && ceq(f, c)) doLine = false;
                else doLine = true;
                u32 px = cdist(e, f) <= cdist(e, hh) ? f : hh;
                if (doLine) {
                    int fg = cdist(f, g), hc = cdist(hh, c);
                    bool shallow = 22 * fg <= 10 * hc && e != g && dd != g;   // steepDirectionThreshold = 2.2
                    bool steep   = 22 * hc <= 10 * fg && e != c && b != c;
                    int kind = shallow ? (steep ? 2 : 0) : (steep ? 1 : 3);
                    xbrzBlend(blk, ds, N, rot, kind, px);
                } else {
                    xbrzBlend(blk, ds, N, rot, 4, px);
                }
            }
        }
    }
}

// ---------------------------------------------------------------- HQ2X / HQ4X (gaya hqx)
// Catatan: deteksi pola memakai ambang YUV hqx (Y>48, U>7, V>6) pada 8 tetangga,
// tetapi aturan pencampurannya tulisan sendiri (bukan tabel 256 kasus asli).
static u32* g_yuv = 0; static long g_yuvCap = 0;

static inline u32 toYuv(u32 c) {
    int r = (c >> 16) & 255, g = (c >> 8) & 255, b = c & 255;
    int y = (306 * r + 601 * g + 117 * b) >> 10;
    int u = ((-173 * r - 339 * g + 512 * b) >> 10) + 128;
    int v = ((512 * r - 429 * g - 83 * b) >> 10) + 128;
    return ((u32)y << 16) | ((u32)u << 8) | (u32)v;
}
static inline bool yDiff(u32 a, u32 b) {
    int dy = (int)(a >> 16) - (int)(b >> 16);
    int du = (int)((a >> 8) & 255) - (int)((b >> 8) & 255);
    int dv = (int)(a & 255) - (int)(b & 255);
    if (dy < 0) dy = -dy; if (du < 0) du = -du; if (dv < 0) dv = -dv;
    return dy > 48 || du > 7 || dv > 6;
}

// warna sudut terluar. A,B = tetangga sisi, Dg = tetangga diagonal.
static u32 hqCorner(u32 c, u32 A, u32 B, u32 Dg, bool dA, bool dB, bool dD,
                    bool simAB, bool simDA, bool simDB) {
    if (!dA && !dB) return c;
    if (dA && !dB) return dD ? (simDA ? wmix(c, A, 3, 1, 2) : wmix(c, A, 7, 1, 3)) : wmix(c, A, 7, 1, 3);
    if (!dA && dB) return dD ? (simDB ? wmix(c, B, 3, 1, 2) : wmix(c, B, 7, 1, 3)) : wmix(c, B, 7, 1, 3);
    // kedua sisi berbeda
    if (simAB) {
        if (simDA || simDB) return wmix(c, mix2(A, B), 5, 3, 3);  // sudut cembung / garis tipis
        return wmix(c, mix2(A, B), 3, 1, 2);
    }
    if (!dD) return c;                                            // diagonal sewarna pusat: pertahankan
    (void)Dg;
    return wmix(c, mix2(A, B), 5, 3, 3);
}

static void hqx2(const u32* p, int ps, int w, int h, u32* d, int ds) {
    const int N = 2;
    int ys = w + 4;
    long need = (long)ys * (h + 4);
    if (need > g_yuvCap) {
        free(g_yuv); g_yuv = (u32*)malloc(need * sizeof(u32)); g_yuvCap = g_yuv ? need : 0;
        if (!g_yuv) return;
    }
    // bidang YUV mengikuti tata letak p (padding 2)
    const u32* pbase = p - 2 * (long)ps - 2;
    for (int y = 0; y < h + 4; ++y)
        for (int x = 0; x < w + 4; ++x) g_yuv[(long)y * ys + x] = toYuv(pbase[(long)y * ps + x]);
    const u32* yv = g_yuv + 2 * (long)ys + 2;

    for (int y = 0; y < h; ++y) {
        const u32* q = p + (long)y * ps;
        const u32* qy = yv + (long)y * ys;
        u32* blk = d + (long)(N * y) * ds;
        for (int x = 0; x < w; ++x) {
            const u32* t = q + x; const u32* ty = qy + x;
            u32 c = t[0];
            u32 w1 = t[-ps - 1], w2 = t[-ps], w3 = t[-ps + 1], w4 = t[-1], w6 = t[1];
            u32 w7 = t[ps - 1],  w8 = t[ps],  w9 = t[ps + 1];
            u32 yc = ty[0];
            bool d1 = yDiff(yc, ty[-ys - 1]), d2 = yDiff(yc, ty[-ys]), d3 = yDiff(yc, ty[-ys + 1]);
            bool d4 = yDiff(yc, ty[-1]), d6 = yDiff(yc, ty[1]);
            bool d7 = yDiff(yc, ty[ys - 1]), d8 = yDiff(yc, ty[ys]), d9 = yDiff(yc, ty[ys + 1]);
            u32* o = blk + N * x;
            if (!(d1 | d2 | d3 | d4 | d6 | d7 | d8 | d9)) {
                for (int r = 0; r < N; ++r) for (int k = 0; k < N; ++k) o[(long)r * ds + k] = c;
                continue;
            }
            // sudut: kiri-atas, kanan-atas, kiri-bawah, kanan-bawah
            u32 tl = hqCorner(c, w2, w4, w1, d2, d4, d1, !yDiff(ty[-ys], ty[-1]), !yDiff(ty[-ys - 1], ty[-ys]), !yDiff(ty[-ys - 1], ty[-1]));
            u32 tr = hqCorner(c, w2, w6, w3, d2, d6, d3, !yDiff(ty[-ys], ty[1]),  !yDiff(ty[-ys + 1], ty[-ys]), !yDiff(ty[-ys + 1], ty[1]));
            u32 bl = hqCorner(c, w8, w4, w7, d8, d4, d7, !yDiff(ty[ys], ty[-1]),  !yDiff(ty[ys - 1], ty[ys]),  !yDiff(ty[ys - 1], ty[-1]));
            u32 br = hqCorner(c, w8, w6, w9, d8, d6, d9, !yDiff(ty[ys], ty[1]),   !yDiff(ty[ys + 1], ty[ys]),  !yDiff(ty[ys + 1], ty[1]));
            o[0] = tl; o[1] = tr; o[ds] = bl; o[ds + 1] = br;
        }
    }
}

// ---------------------------------------------------------------- Scanlines / Scanlines Vivid / Grayscale / Vivid
static inline u32 dark(u32 c) {                  // ~62% kecerahan
    return 0xFF000000u | (((c >> 1) & 0x7F7F7Fu) + ((c >> 3) & 0x1F1F1Fu));
}

// Hitungan warna Vivid untuk satu piksel: kontras ringan + saturasi x1.48.
static inline u32 vividCalc(u32 c) {
    static u8 lut[1536]; static bool init = false;     // kontras ringan + clamp, indeks = v + 512
    if (!init) {
        for (int i = 0; i < 1536; ++i) {
            int v = i - 512;
            v = (((v - 128) * 276) >> 8) + 128;
            lut[i] = (u8)(v < 0 ? 0 : (v > 255 ? 255 : v));
        }
        init = true;
    }
    int R = (c >> 16) & 255, G = (c >> 8) & 255, B = c & 255;
    int l = (77 * R + 150 * G + 29 * B) >> 8;
    R = l + (((R - l) * 380) >> 8); G = l + (((G - l) * 380) >> 8); B = l + (((B - l) * 380) >> 8);   // saturasi x1.48
    if (R < -500) R = -500; if (R > 1000) R = 1000;
    if (G < -500) G = -500; if (G > 1000) G = 1000;
    if (B < -500) B = -500; if (B > 1000) B = 1000;
    return 0xFF000000u | ((u32)lut[R + 512] << 16) | ((u32)lut[G + 512] << 8) | lut[B + 512];
}

// Tabel hasil Vivid untuk semua 32768 warna RGB555 (warna PSX memang 15-bit), dibuat sekali (128 KB).
// Per piksel cukup satu pencarian tabel. Bila memori tidak cukup, jatuh kembali ke hitungan langsung.
static u32* g_vividTab = 0;
static bool g_vividTried = false;

static void vividBuild() {
    g_vividTried = true;
    g_vividTab = (u32*)malloc(32768 * sizeof(u32));
    if (!g_vividTab) return;
    for (int i = 0; i < 32768; ++i) {
        u32 r = (i >> 10) & 31, g = (i >> 5) & 31, b = i & 31;
        r = (r << 3) | (r >> 2); g = (g << 3) | (g >> 2); b = (b << 3) | (b >> 2);
        g_vividTab[i] = vividCalc((r << 16) | (g << 8) | b);
    }
}

static void vividRow(const u32* r, u32* o, int w) {
    if (!g_vividTried) vividBuild();
    if (g_vividTab) {
        const u32* t = g_vividTab;
        for (int x = 0; x < w; ++x) {
            u32 c = r[x];
            o[x] = t[((c >> 9) & 0x7C00) | ((c >> 6) & 0x3E0) | ((c >> 3) & 31)];
        }
    } else {
        for (int x = 0; x < w; ++x) o[x] = vividCalc(r[x]);
    }
}

static void vivid(const u32* s, int ss, int w, int h, u32* d, int ds) {
    for (int y = 0; y < h; ++y) vividRow(s + (long)y * ss, d + (long)y * ds, w);
}

// viv = true: warna dibuat vivid dulu, baru diberi garis gelap (Scanlines Vivid)
static void scanlines(const u32* s, int ss, int w, int h, u32* d, int ds, int oh, bool viv) {
    bool twice = (oh == h * 2);
    for (int y = 0; y < h; ++y) {
        const u32* r = s + (long)y * ss;
        u32* a = d + (long)(twice ? 2 * y : y) * ds;
        if (viv) vividRow(r, a, w);
        else     memcpy(a, r, (size_t)w * sizeof(u32));
        if (twice) {
            u32* b = a + ds;
            for (int x = 0; x < w; ++x) b[x] = dark(a[x]);
        } else if (y & 1) {
            for (int x = 0; x < w; ++x) a[x] = dark(a[x]);
        }
    }
}

static void grayscale(const u32* s, int ss, int w, int h, u32* d, int ds) {
    for (int y = 0; y < h; ++y) {
        const u32* r = s + (long)y * ss; u32* o = d + (long)y * ds;
        for (int x = 0; x < w; ++x) {
            u32 c = r[x];
            u32 l = (77 * ((c >> 16) & 255) + 150 * ((c >> 8) & 255) + 29 * (c & 255)) >> 8;
            o[x] = 0xFF000000u | (l * 0x010101u);
        }
    }
}

// ---------------------------------------------------------------- FXAA (pendekatan CPU, tanpa pencarian ujung tepi)
static u8* g_luma = 0; static long g_lumaCap = 0;
static int* g_xmap = 0; static int g_xmapCap = 0;

static void fxaa(const u32* s, int ss, int sw, int sh, u32* d, int ds, int tw, int th) {
    long need = (long)tw * th;
    if (need > g_lumaCap) { free(g_luma); g_luma = (u8*)malloc(need); g_lumaCap = g_luma ? need : 0; if (!g_luma) return; }
    if (tw > g_xmapCap) { free(g_xmap); g_xmap = (int*)malloc(sizeof(int) * tw); g_xmapCap = g_xmap ? tw : 0; if (!g_xmap) return; }
    for (int x = 0; x < tw; ++x) g_xmap[x] = (int)((long)x * sw / tw);
    // 1) skala nearest ke ukuran target + bidang luma
    for (int y = 0; y < th; ++y) {
        const u32* r = s + (long)((long)y * sh / th) * ss;
        u32* o = d + (long)y * ds; u8* lu = g_luma + (long)y * tw;
        for (int x = 0; x < tw; ++x) {
            u32 c = r[g_xmap[x]];
            o[x] = c;
            lu[x] = (u8)((77 * ((c >> 16) & 255) + 150 * ((c >> 8) & 255) + 29 * (c & 255)) >> 8);
        }
    }
    // 2) antialias tepi
    for (int y = 1; y < th - 1; ++y) {
        const u8* L = g_luma + (long)y * tw;
        u32* o = d + (long)y * ds;
        for (int x = 1; x < tw - 1; ++x) {
            int m = L[x], n = L[x - tw], so = L[x + tw], wv = L[x - 1], e = L[x + 1];
            int mx = m, mn = m;
            if (n > mx) mx = n; if (so > mx) mx = so; if (wv > mx) mx = wv; if (e > mx) mx = e;
            if (n < mn) mn = n; if (so < mn) mn = so; if (wv < mn) mn = wv; if (e < mn) mn = e;
            int range = mx - mn;
            int thr = mx >> 3; if (thr < 10) thr = 10;
            if (range < thr) continue;
            int nw = L[x - tw - 1], ne = L[x - tw + 1], sw2 = L[x + tw - 1], se = L[x + tw + 1];
            int eh1 = -2 * m + n + so, ev1 = -2 * m + wv + e;
            int eh2 = -2 * e + ne + se, ev2 = -2 * n + nw + ne;
            int eh3 = -2 * wv + nw + sw2, ev3 = -2 * so + sw2 + se;
            int eh = abs(eh3) + abs(eh1) * 2 + abs(eh2);
            int ev = abs(ev3) + abs(ev1) * 2 + abs(ev2);
            bool horz = eh >= ev;
            int a = horz ? n : wv, b = horz ? so : e;      // dua sisi tegak lurus tepi
            int gA = a - m, gB = b - m;
            bool pickA = abs(gA) >= abs(gB);
            int subA = 2 * (n + so + wv + e) + nw + sw2 + ne + se;
            int subB = subA / 12 - m; if (subB < 0) subB = -subB;
            int c256 = subB * 256 / range; if (c256 > 256) c256 = 256;
            int D = 768 - 2 * c256, E = (c256 * c256) >> 8, F = (D * E) >> 8;
            int G = (F * F) >> 8, H = (G * 3) >> 2;           // subpix 0.75
            int off = H > 96 ? H : 96;                         // minimal ~0.375 piksel menuju sisi curam
            u32 nb;
            if (horz) nb = pickA ? o[x - ds] : o[x + ds];
            else      nb = pickA ? o[x - 1]  : o[x + 1];
            o[x] = wmix(o[x], nb, 256 - off, off, 8);
        }
    }
}

// ---------------------------------------------------------------- pintu masuk
void fltRun(int eff, const unsigned* src, int ss, int sw, int sh, unsigned* dst, int ds, int ow, int oh) {
    switch (eff) {
    case FLT_SCALE2X: case FLT_SCALE3X: case FLT_SAI2X: case FLT_XBRZ2X: case FLT_XBRZ3X: case FLT_HQ2X: case FLT_HQ4X: {
        int ps; const u32* p = padSrc(src, ss, sw, sh, &ps);
        if (!p) return;
        if (eff == FLT_SCALE2X) scale2x(p, ps, sw, sh, dst, ds);
        else if (eff == FLT_SCALE3X) scale3x(p, ps, sw, sh, dst, ds);
        else if (eff == FLT_SAI2X) super2xsai(p, ps, sw, sh, dst, ds);
        else if (eff == FLT_XBRZ2X) xbrz(p, ps, sw, sh, dst, ds, 2);
        else if (eff == FLT_XBRZ3X) xbrz(p, ps, sw, sh, dst, ds, 3);
        else if (eff == FLT_HQ2X) hqx2(p, ps, sw, sh, dst, ds);
        else {                       // HQ4X: Scale2x (tepi terarah) -> hq 2x lagi
            int w2 = sw * 2, h2 = sh * 2, ps2 = w2 + 4;
            u32* tmp = (u32*)malloc((size_t)(w2 + 4) * (h2 + 4) * sizeof(u32));
            if (tmp) {
                u32* t0 = tmp + 2 * (long)ps2 + 2;
                scale2x(p, ps, sw, sh, t0, ps2);
                for (int y = 0; y < h2; ++y) {          // isi padding tepi
                    u32* row = t0 + (long)y * ps2;
                    row[-1] = row[-2] = row[0]; row[w2] = row[w2 + 1] = row[w2 - 1];
                }
                for (int k = 1; k <= 2; ++k) {
                    memcpy(tmp + (long)(2 - k) * ps2, t0 - 2, (size_t)ps2 * sizeof(u32));
                    memcpy(tmp + (long)(2 + h2 - 1 + k) * ps2, t0 + (long)(h2 - 1) * ps2 - 2, (size_t)ps2 * sizeof(u32));
                }
                hqx2(t0, ps2, w2, h2, dst, ds);
                free(tmp);
            }
        }
        break; }
    case FLT_FXAA:      fxaa(src, ss, sw, sh, dst, ds, ow, oh); break;
    case FLT_SCANLINES:       scanlines(src, ss, sw, sh, dst, ds, oh, false); break;
    case FLT_SCANLINES_VIVID: scanlines(src, ss, sw, sh, dst, ds, oh, true); break;
    case FLT_GRAY:      grayscale(src, ss, sw, sh, dst, ds); break;
    case FLT_VIVID:     vivid(src, ss, sw, sh, dst, ds); break;
    default: break;
    }
}
