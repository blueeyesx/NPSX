#include "filters.h"
#include <string.h>

const char* videoFilterName(int filter) {
    static const char* NAMES[VF_COUNT] = {
        "None",
        "Nearest-neighbor",
        "Scale2x",
        "Scale3x",
        "HQ2X Original",
        "HQ4X Original",
        "xBRZ 2x",
        "xBRZ 3x",
        "Super 2xSaI",
        "FXAA",
        "Scanlines",
        "Vivid"
    };
    if (filter < 0 || filter >= VF_COUNT) return NAMES[VF_NEAREST];
    return NAMES[filter];
}

static inline int iabs(int v) { return v < 0 ? -v : v; }
static inline int iclamp(int v, int lo, int hi) { return v < lo ? lo : (v > hi ? hi : v); }

static inline quint16 pxAt(const char* src, size_t pitch, int w, int h, int x, int y) {
    if (x < 0) x = 0; else if (x >= w) x = w - 1;
    if (y < 0) y = 0; else if (y >= h) y = h - 1;
    return ((const quint16*)(src + (size_t)y * pitch))[x];
}

// Blend cepat 50:50, 75:25, dan 87.5:12.5 langsung pada RGB565
static inline quint16 mix11(quint16 a, quint16 b) {
    return (quint16)((((a ^ b) & 0xF7DEu) >> 1) + (a & b));
}

static inline quint16 mix31(quint16 a, quint16 b) {
    return mix11(a, mix11(a, b));
}

static inline quint16 mix71(quint16 a, quint16 b) {
    return mix11(a, mix31(a, b));
}

static inline quint16 mix53(quint16 a, quint16 b) {
    return mix11(mix11(a, b), mix31(a, b));
}

static inline quint16 qMix(quint16 a, quint16 b, quint16 c, quint16 d) {
    return mix11(mix11(a, b), mix11(c, d));
}

static inline void ensureRgb16(QImage& dst, unsigned w, unsigned h) {
    if (dst.width() != (int)w || dst.height() != (int)h || dst.format() != QImage::Format_RGB16)
        dst = QImage(w, h, QImage::Format_RGB16);
}

// ---------- 0. None (tanpa scaling/filter) ----------
static void filterNone(const char* src, unsigned w, unsigned h, size_t pitch, QImage& dst) {
    ensureRgb16(dst, w, h);
    const size_t rowBytes = (size_t)w * 2;
    if (pitch == rowBytes && (size_t)dst.bytesPerLine() == rowBytes) {
        memcpy(dst.bits(), src, rowBytes * h);
    } else {
        for (unsigned y = 0; y < h; ++y)
            memcpy(dst.scanLine(y), src + (size_t)y * pitch, rowBytes);
    }
}

// ---------- 1. Nearest-neighbor (2x integer cepat) ----------
static void filterNearest(const char* src, unsigned w, unsigned h, size_t pitch, QImage& dst) {
    if (w > 320 || h > 240) { filterNone(src, w, h, pitch, dst); return; }
    const unsigned dw = w * 2, dh = h * 2;
    ensureRgb16(dst, dw, dh);
    const size_t dstStride = (size_t)dw * 2;
    for (unsigned y = 0; y < h; ++y) {
        const quint16* s = (const quint16*)(src + (size_t)y * pitch);
        quint32* d0 = (quint32*)dst.scanLine(y * 2);
        for (unsigned x = 0; x < w; ++x) {
            quint32 px = s[x];
            d0[x] = px | (px << 16);
        }
        memcpy(dst.scanLine(y * 2 + 1), d0, dstStride);
    }
}

// ---------- 2. Scale2x (EPX) ----------
static void filterScale2x(const char* src, unsigned w, unsigned h, size_t pitch, QImage& dst) {
    if (w > 480 || h > 360) { filterNone(src, w, h, pitch, dst); return; }
    const int W = (int)w, H = (int)h;
    ensureRgb16(dst, w * 2, h * 2);
    for (int y = 0; y < H; ++y) {
        const quint16* rM = (const quint16*)(src + (size_t)(y > 0 ? y - 1 : 0) * pitch);
        const quint16* r0 = (const quint16*)(src + (size_t)y * pitch);
        const quint16* rP = (const quint16*)(src + (size_t)(y + 1 < H ? y + 1 : H - 1) * pitch);
        quint16* d0 = (quint16*)dst.scanLine(y * 2);
        quint16* d1 = (quint16*)dst.scanLine(y * 2 + 1);
        for (int x = 0; x < W; ++x) {
            int xm = x > 0 ? x - 1 : 0;
            int xp = x + 1 < W ? x + 1 : W - 1;
            quint16 B = rM[x], D = r0[xm], E = r0[x], F = r0[xp], Hc = rP[x];
            quint16 E0 = E, E1 = E, E2 = E, E3 = E;
            if (B != Hc && D != F) {
                if (D == B) E0 = D;
                if (B == F) E1 = F;
                if (D == Hc) E2 = D;
                if (Hc == F) E3 = F;
            }
            d0[x * 2]     = E0;
            d0[x * 2 + 1] = E1;
            d1[x * 2]     = E2;
            d1[x * 2 + 1] = E3;
        }
    }
}

// ---------- 3. Scale3x ----------
static void filterScale3x(const char* src, unsigned w, unsigned h, size_t pitch, QImage& dst) {
    if (w > 426 || h > 320) { filterScale2x(src, w, h, pitch, dst); return; }
    const int W = (int)w, H = (int)h;
    ensureRgb16(dst, w * 3, h * 3);
    for (int y = 0; y < H; ++y) {
        const quint16* rM = (const quint16*)(src + (size_t)(y > 0 ? y - 1 : 0) * pitch);
        const quint16* r0 = (const quint16*)(src + (size_t)y * pitch);
        const quint16* rP = (const quint16*)(src + (size_t)(y + 1 < H ? y + 1 : H - 1) * pitch);
        quint16* d0 = (quint16*)dst.scanLine(y * 3);
        quint16* d1 = (quint16*)dst.scanLine(y * 3 + 1);
        quint16* d2 = (quint16*)dst.scanLine(y * 3 + 2);
        for (int x = 0; x < W; ++x) {
            int xm = x > 0 ? x - 1 : 0;
            int xp = x + 1 < W ? x + 1 : W - 1;
            quint16 A = rM[xm], B = rM[x], C = rM[xp];
            quint16 D = r0[xm], E = r0[x], F = r0[xp];
            quint16 G = rP[xm], Hc = rP[x], I = rP[xp];
            quint16 E0 = E, E1 = E, E2 = E, E3 = E, E4 = E, E5 = E, E6 = E, E7 = E, E8 = E;
            if (B != Hc && D != F) {
                E0 = (D == B) ? D : E;
                E1 = ((D == B && E != C) || (B == F && E != A)) ? B : E;
                E2 = (B == F) ? F : E;
                E3 = ((D == B && E != G) || (D == Hc && E != A)) ? D : E;
                E5 = ((B == F && E != I) || (Hc == F && E != C)) ? F : E;
                E6 = (D == Hc) ? D : E;
                E7 = ((D == Hc && E != I) || (Hc == F && E != G)) ? Hc : E;
                E8 = (Hc == F) ? F : E;
            }
            int x3 = x * 3;
            d0[x3] = E0; d0[x3 + 1] = E1; d0[x3 + 2] = E2;
            d1[x3] = E3; d1[x3 + 1] = E4; d1[x3 + 2] = E5;
            d2[x3] = E6; d2[x3 + 1] = E7; d2[x3 + 2] = E8;
        }
    }
}

// ---------- 4 & 5. HQ2X Original & HQ4X Original (YUV threshold + subpixel edge interpolation) ----------
static inline bool hqDiff(quint16 c1, quint16 c2) {
    if (c1 == c2) return false;
    int r1 = (c1 >> 8) & 0xF8, g1 = (c1 >> 3) & 0xFC, b1 = (c1 << 3) & 0xF8;
    int r2 = (c2 >> 8) & 0xF8, g2 = (c2 >> 3) & 0xFC, b2 = (c2 << 3) & 0xF8;
    int y1 = (r1 + 2 * g1 + b1) >> 2, y2 = (r2 + 2 * g2 + b2) >> 2;
    if (iabs(y1 - y2) > 48) return true;
    int u1 = r1 - b1, u2 = r2 - b2;
    if (iabs(u1 - u2) > 28) return true;
    int v1 = (2 * g1 - r1 - b1) >> 1, v2 = (2 * g2 - r2 - b2) >> 1;
    return iabs(v1 - v2) > 24;
}

static inline quint16 hqCorner2x(quint16 E, quint16 adj1, quint16 adj2, quint16 diag,
                                 bool d1, bool d2, bool dDiag) {
    // adj1 = vertikal/horizontal 1, adj2 = ortogonalnya, diag = sudut diagonal
    if (!hqDiff(adj1, adj2)) {
        if (d1 && d2) return mix31(E, mix11(adj1, adj2));
        if (!d1 && !d2 && dDiag) return mix31(E, diag);
    }
    if (!d1 && d2 && !hqDiff(adj2, diag)) return mix31(E, adj2);
    if (!d2 && d1 && !hqDiff(adj1, diag)) return mix31(E, adj1);
    return E;
}

static void filterHq2x(const char* src, unsigned w, unsigned h, size_t pitch, QImage& dst) {
    if (w > 480 || h > 360) { filterNone(src, w, h, pitch, dst); return; }
    const int W = (int)w, H = (int)h;
    ensureRgb16(dst, w * 2, h * 2);
    for (int y = 0; y < H; ++y) {
        const quint16* rM = (const quint16*)(src + (size_t)(y > 0 ? y - 1 : 0) * pitch);
        const quint16* r0 = (const quint16*)(src + (size_t)y * pitch);
        const quint16* rP = (const quint16*)(src + (size_t)(y + 1 < H ? y + 1 : H - 1) * pitch);
        quint16* out0 = (quint16*)dst.scanLine(y * 2);
        quint16* out1 = (quint16*)dst.scanLine(y * 2 + 1);
        for (int x = 0; x < W; ++x) {
            int xm = x > 0 ? x - 1 : 0;
            int xp = x + 1 < W ? x + 1 : W - 1;
            quint16 w1 = rM[xm], w2 = rM[x], w3 = rM[xp];
            quint16 w4 = r0[xm], E  = r0[x], w6 = r0[xp];
            quint16 w7 = rP[xm], w8 = rP[x], w9 = rP[xp];
            bool d1 = hqDiff(E, w1), d2 = hqDiff(E, w2), d3 = hqDiff(E, w3);
            bool d4 = hqDiff(E, w4),                     d6 = hqDiff(E, w6);
            bool d7 = hqDiff(E, w7), d8 = hqDiff(E, w8), d9 = hqDiff(E, w9);
            out0[x * 2]     = hqCorner2x(E, w2, w4, w1, d2, d4, d1);
            out0[x * 2 + 1] = hqCorner2x(E, w2, w6, w3, d2, d6, d3);
            out1[x * 2]     = hqCorner2x(E, w8, w4, w7, d8, d4, d7);
            out1[x * 2 + 1] = hqCorner2x(E, w8, w6, w9, d8, d6, d9);
        }
    }
}

static inline void hqQuad4x(quint16 E, quint16 vAdj, quint16 hAdj, quint16 diag,
                            bool dv, bool dh, bool dd,
                            quint16& p00, quint16& p10, quint16& p01, quint16& p11) {
    // p00 = paling dekat ke sudut luar, p11 = paling dekat ke pusat piksel E
    p00 = p10 = p01 = p11 = E;
    if (!hqDiff(vAdj, hAdj) && dv && dh) {
        quint16 m = mix11(vAdj, hAdj);
        p00 = mix11(E, m);
        p10 = mix31(E, m);
        p01 = mix31(E, m);
        p11 = mix71(E, m);
    } else if (!hqDiff(vAdj, hAdj) && !dv && !dh && dd) {
        p00 = mix31(E, diag);
        p10 = mix71(E, diag);
        p01 = mix71(E, diag);
    } else if (!dv && dh && !hqDiff(hAdj, diag)) {
        p00 = mix11(E, hAdj);
        p01 = mix31(E, hAdj);
        p10 = mix71(E, hAdj);
    } else if (!dh && dv && !hqDiff(vAdj, diag)) {
        p00 = mix11(E, vAdj);
        p10 = mix31(E, vAdj);
        p01 = mix71(E, vAdj);
    }
}

static void filterHq4x(const char* src, unsigned w, unsigned h, size_t pitch, QImage& dst) {
    if (w > 320 || h > 240) { filterHq2x(src, w, h, pitch, dst); return; }
    const int W = (int)w, H = (int)h;
    ensureRgb16(dst, w * 4, h * 4);
    for (int y = 0; y < H; ++y) {
        const quint16* rM = (const quint16*)(src + (size_t)(y > 0 ? y - 1 : 0) * pitch);
        const quint16* r0 = (const quint16*)(src + (size_t)y * pitch);
        const quint16* rP = (const quint16*)(src + (size_t)(y + 1 < H ? y + 1 : H - 1) * pitch);
        quint16* o0 = (quint16*)dst.scanLine(y * 4);
        quint16* o1 = (quint16*)dst.scanLine(y * 4 + 1);
        quint16* o2 = (quint16*)dst.scanLine(y * 4 + 2);
        quint16* o3 = (quint16*)dst.scanLine(y * 4 + 3);
        for (int x = 0; x < W; ++x) {
            int xm = x > 0 ? x - 1 : 0;
            int xp = x + 1 < W ? x + 1 : W - 1;
            quint16 w1 = rM[xm], w2 = rM[x], w3 = rM[xp];
            quint16 w4 = r0[xm], E  = r0[x], w6 = r0[xp];
            quint16 w7 = rP[xm], w8 = rP[x], w9 = rP[xp];
            bool d1 = hqDiff(E, w1), d2 = hqDiff(E, w2), d3 = hqDiff(E, w3);
            bool d4 = hqDiff(E, w4),                     d6 = hqDiff(E, w6);
            bool d7 = hqDiff(E, w7), d8 = hqDiff(E, w8), d9 = hqDiff(E, w9);
            int x4 = x * 4;
            hqQuad4x(E, w2, w4, w1, d2, d4, d1, o0[x4],     o0[x4 + 1], o1[x4],     o1[x4 + 1]);
            hqQuad4x(E, w2, w6, w3, d2, d6, d3, o0[x4 + 3], o0[x4 + 2], o1[x4 + 3], o1[x4 + 2]);
            hqQuad4x(E, w8, w4, w7, d8, d4, d7, o3[x4],     o3[x4 + 1], o2[x4],     o2[x4 + 1]);
            hqQuad4x(E, w8, w6, w9, d8, d6, d9, o3[x4 + 3], o3[x4 + 2], o2[x4 + 3], o2[x4 + 2]);
        }
    }
}

// ---------- 6 & 7. xBRZ 2x & xBRZ 3x (Integer Edge-Directed Interpolation) ----------
static inline int xbrDist(quint16 a, quint16 b) {
    if (a == b) return 0;
    int dr = iabs(((a >> 8) & 0xF8) - ((b >> 8) & 0xF8));
    int dg = iabs(((a >> 3) & 0xFC) - ((b >> 3) & 0xFC));
    int db = iabs(((a << 3) & 0xF8) - ((b << 3) & 0xF8));
    return dr * 2 + dg * 4 + db * 3;
}

static inline bool xbrEq(quint16 a, quint16 b) {
    return xbrDist(a, b) < 48;
}

static inline void xbrCorner2x(quint16 A, quint16 B, quint16 C,
                               quint16 D, quint16 E, quint16 F, quint16 F4,
                               quint16 G, quint16 H, quint16 I, quint16 I4,
                               quint16 H5, quint16 I5,
                               quint16& eCorner, quint16& eSideH, quint16& eSideV) {
    int e_i = xbrDist(E, I);
    int h_f = xbrDist(H, F);
    int lhs = e_i + xbrDist(E, A) + xbrDist(I, I5) + xbrDist(I, F4) + 4 * h_f;
    int rhs = xbrDist(H, C) + xbrDist(H, G) + xbrDist(F, B) + xbrDist(F, I4) + 4 * e_i;
    if (lhs < rhs && (!xbrEq(E, F) || !xbrEq(E, H))) {
        quint16 px = (xbrDist(E, F) <= xbrDist(E, H)) ? F : H;
        int fg = xbrDist(F, G);
        int hc = xbrDist(H, C);
        bool shallow = (fg * 2 <= hc) && !xbrEq(E, G) && !xbrEq(D, G);
        bool steep   = (hc * 2 <= fg) && !xbrEq(E, C) && !xbrEq(B, C);
        if (shallow && steep) {
            eCorner = mix31(px, E);
            eSideH  = mix31(E, px);
            eSideV  = mix31(E, px);
        } else if (shallow) {
            eCorner = mix31(px, E);
            eSideH  = mix31(E, px);
        } else if (steep) {
            eCorner = mix31(px, E);
            eSideV  = mix31(E, px);
        } else {
            eCorner = mix11(E, px);
        }
        (void)H5;
    }
}

static void filterXbrz2x(const char* src, unsigned w, unsigned h, size_t pitch, QImage& dst) {
    if (w > 480 || h > 360) { filterNone(src, w, h, pitch, dst); return; }
    const int W = (int)w, H = (int)h;
    ensureRgb16(dst, w * 2, h * 2);
    for (int y = 0; y < H; ++y) {
        quint16* d0 = (quint16*)dst.scanLine(y * 2);
        quint16* d1 = (quint16*)dst.scanLine(y * 2 + 1);
        for (int x = 0; x < W; ++x) {
            quint16 A1 = pxAt(src, pitch, W, H, x - 1, y - 2);
            quint16 B1 = pxAt(src, pitch, W, H, x,     y - 2);
            quint16 C1 = pxAt(src, pitch, W, H, x + 1, y - 2);
            quint16 A0 = pxAt(src, pitch, W, H, x - 2, y - 1);
            quint16 A  = pxAt(src, pitch, W, H, x - 1, y - 1);
            quint16 B  = pxAt(src, pitch, W, H, x,     y - 1);
            quint16 C  = pxAt(src, pitch, W, H, x + 1, y - 1);
            quint16 C4 = pxAt(src, pitch, W, H, x + 2, y - 1);
            quint16 D0 = pxAt(src, pitch, W, H, x - 2, y);
            quint16 D  = pxAt(src, pitch, W, H, x - 1, y);
            quint16 E  = pxAt(src, pitch, W, H, x,     y);
            quint16 F  = pxAt(src, pitch, W, H, x + 1, y);
            quint16 F4 = pxAt(src, pitch, W, H, x + 2, y);
            quint16 G0 = pxAt(src, pitch, W, H, x - 2, y + 1);
            quint16 G  = pxAt(src, pitch, W, H, x - 1, y + 1);
            quint16 Hc = pxAt(src, pitch, W, H, x,     y + 1);
            quint16 I  = pxAt(src, pitch, W, H, x + 1, y + 1);
            quint16 I4 = pxAt(src, pitch, W, H, x + 2, y + 1);
            quint16 G5 = pxAt(src, pitch, W, H, x - 1, y + 2);
            quint16 H5 = pxAt(src, pitch, W, H, x,     y + 2);
            quint16 I5 = pxAt(src, pitch, W, H, x + 1, y + 2);

            quint16 E0 = E, E1 = E, E2 = E, E3 = E;
            xbrCorner2x(A, B, C, D, E, F, F4, G, Hc, I, I4, H5, I5, E3, E2, E1);
            xbrCorner2x(C, F, I, B, E, Hc, H5, A, D, G, G5, D0, G0, E2, E0, E3);
            xbrCorner2x(I, Hc, G, F, E, D, D0, C, B, A, A0, B1, A1, E0, E1, E2);
            xbrCorner2x(G, D, A, Hc, E, B, B1, I, F, C, C4, F4, C1, E1, E3, E0);
            d0[x * 2]     = E0;
            d0[x * 2 + 1] = E1;
            d1[x * 2]     = E2;
            d1[x * 2 + 1] = E3;
        }
    }
}

static inline void xbrCorner3x(quint16 A, quint16 B, quint16 C,
                               quint16 D, quint16 E, quint16 F, quint16 F4,
                               quint16 G, quint16 H, quint16 I, quint16 I4,
                               quint16 H5, quint16 I5,
                               quint16& eCorner, quint16& eNearH, quint16& eNearV,
                               quint16& eFarH, quint16& eFarV) {
    int e_i = xbrDist(E, I);
    int h_f = xbrDist(H, F);
    int lhs = e_i + xbrDist(E, A) + xbrDist(I, I5) + xbrDist(I, F4) + 4 * h_f;
    int rhs = xbrDist(H, C) + xbrDist(H, G) + xbrDist(F, B) + xbrDist(F, I4) + 4 * e_i;
    if (lhs < rhs && (!xbrEq(E, F) || !xbrEq(E, H))) {
        quint16 px = (xbrDist(E, F) <= xbrDist(E, H)) ? F : H;
        int fg = xbrDist(F, G);
        int hc = xbrDist(H, C);
        bool shallow = (fg * 2 <= hc) && !xbrEq(E, G) && !xbrEq(D, G);
        bool steep   = (hc * 2 <= fg) && !xbrEq(E, C) && !xbrEq(B, C);
        eCorner = px;
        if (shallow && steep) {
            eNearH = mix31(px, E);
            eNearV = mix31(px, E);
            eFarH  = mix71(E, px);
            eFarV  = mix71(E, px);
        } else if (shallow) {
            eNearH = mix31(px, E);
            eNearV = mix11(E, px);
            eFarH  = mix71(E, px);
        } else if (steep) {
            eNearH = mix11(E, px);
            eNearV = mix31(px, E);
            eFarV  = mix71(E, px);
        } else {
            eNearH = mix11(E, px);
            eNearV = mix11(E, px);
        }
        (void)H5;
    }
}

static void filterXbrz3x(const char* src, unsigned w, unsigned h, size_t pitch, QImage& dst) {
    if (w > 426 || h > 320) { filterXbrz2x(src, w, h, pitch, dst); return; }
    const int W = (int)w, H = (int)h;
    ensureRgb16(dst, w * 3, h * 3);
    for (int y = 0; y < H; ++y) {
        quint16* d0 = (quint16*)dst.scanLine(y * 3);
        quint16* d1 = (quint16*)dst.scanLine(y * 3 + 1);
        quint16* d2 = (quint16*)dst.scanLine(y * 3 + 2);
        for (int x = 0; x < W; ++x) {
            quint16 A1 = pxAt(src, pitch, W, H, x - 1, y - 2);
            quint16 B1 = pxAt(src, pitch, W, H, x,     y - 2);
            quint16 C1 = pxAt(src, pitch, W, H, x + 1, y - 2);
            quint16 A0 = pxAt(src, pitch, W, H, x - 2, y - 1);
            quint16 A  = pxAt(src, pitch, W, H, x - 1, y - 1);
            quint16 B  = pxAt(src, pitch, W, H, x,     y - 1);
            quint16 C  = pxAt(src, pitch, W, H, x + 1, y - 1);
            quint16 C4 = pxAt(src, pitch, W, H, x + 2, y - 1);
            quint16 D0 = pxAt(src, pitch, W, H, x - 2, y);
            quint16 D  = pxAt(src, pitch, W, H, x - 1, y);
            quint16 E  = pxAt(src, pitch, W, H, x,     y);
            quint16 F  = pxAt(src, pitch, W, H, x + 1, y);
            quint16 F4 = pxAt(src, pitch, W, H, x + 2, y);
            quint16 G0 = pxAt(src, pitch, W, H, x - 2, y + 1);
            quint16 G  = pxAt(src, pitch, W, H, x - 1, y + 1);
            quint16 Hc = pxAt(src, pitch, W, H, x,     y + 1);
            quint16 I  = pxAt(src, pitch, W, H, x + 1, y + 1);
            quint16 I4 = pxAt(src, pitch, W, H, x + 2, y + 1);
            quint16 G5 = pxAt(src, pitch, W, H, x - 1, y + 2);
            quint16 H5 = pxAt(src, pitch, W, H, x,     y + 2);
            quint16 I5 = pxAt(src, pitch, W, H, x + 1, y + 2);

            quint16 E0 = E, E1 = E, E2 = E, E3 = E, E4 = E, E5 = E, E6 = E, E7 = E, E8 = E;
            xbrCorner3x(A, B, C, D, E, F, F4, G, Hc, I, I4, H5, I5, E8, E7, E5, E6, E2);
            xbrCorner3x(C, F, I, B, E, Hc, H5, A, D, G, G5, D0, G0, E6, E3, E7, E0, E8);
            xbrCorner3x(I, Hc, G, F, E, D, D0, C, B, A, A0, B1, A1, E0, E1, E3, E2, E6);
            xbrCorner3x(G, D, A, Hc, E, B, B1, I, F, C, C4, F4, C1, E2, E5, E1, E8, E0);
            int x3 = x * 3;
            d0[x3] = E0; d0[x3 + 1] = E1; d0[x3 + 2] = E2;
            d1[x3] = E3; d1[x3 + 1] = E4; d1[x3 + 2] = E5;
            d2[x3] = E6; d2[x3 + 1] = E7; d2[x3 + 2] = E8;
        }
    }
}

// ---------- 8. Super 2xSaI (Kreed RGB565) ----------
static inline int saiResult1(quint16 a, quint16 b, quint16 c, quint16 d) {
    int x = 0, y = 0, r = 0;
    if (a == c) ++x; else if (b == c) ++y;
    if (a == d) ++x; else if (b == d) ++y;
    if (x <= 1) ++r;
    if (y <= 1) --r;
    return r;
}

static inline int saiResult2(quint16 a, quint16 b, quint16 c, quint16 d) {
    int x = 0, y = 0, r = 0;
    if (a == c) ++x; else if (b == c) ++y;
    if (a == d) ++x; else if (b == d) ++y;
    if (x <= 1) --r;
    if (y <= 1) ++r;
    return r;
}

static void filterSuper2xSaI(const char* src, unsigned w, unsigned h, size_t pitch, QImage& dst) {
    if (w > 480 || h > 360) { filterNone(src, w, h, pitch, dst); return; }
    const int W = (int)w, H = (int)h;
    ensureRgb16(dst, w * 2, h * 2);
    for (int y = 0; y < H; ++y) {
        quint16* d0 = (quint16*)dst.scanLine(y * 2);
        quint16* d1 = (quint16*)dst.scanLine(y * 2 + 1);
        for (int x = 0; x < W; ++x) {
            quint16 I = pxAt(src, pitch, W, H, x - 1, y - 1);
            quint16 E = pxAt(src, pitch, W, H, x,     y - 1);
            quint16 F = pxAt(src, pitch, W, H, x + 1, y - 1);
            quint16 J = pxAt(src, pitch, W, H, x + 2, y - 1);

            quint16 G = pxAt(src, pitch, W, H, x - 1, y);
            quint16 A = pxAt(src, pitch, W, H, x,     y);
            quint16 B = pxAt(src, pitch, W, H, x + 1, y);
            quint16 K = pxAt(src, pitch, W, H, x + 2, y);

            quint16 Hc = pxAt(src, pitch, W, H, x - 1, y + 1);
            quint16 C  = pxAt(src, pitch, W, H, x,     y + 1);
            quint16 D  = pxAt(src, pitch, W, H, x + 1, y + 1);
            quint16 L  = pxAt(src, pitch, W, H, x + 2, y + 1);

            quint16 M = pxAt(src, pitch, W, H, x - 1, y + 2);
            quint16 N = pxAt(src, pitch, W, H, x,     y + 2);
            quint16 O = pxAt(src, pitch, W, H, x + 1, y + 2);

            quint16 p00 = A, p10, p01, p11;
            if (A == D && B != C) {
                p11 = A;
                p10 = mix11(A, B);
                p01 = mix11(A, C);
            } else if (B == C && A != D) {
                p11 = B;
                p10 = mix11(A, B);
                p01 = mix11(B, C);
            } else if (A == D && B == C) {
                if (A == B) {
                    p11 = p10 = p01 = A;
                } else {
                    int r = saiResult1(A, B, G, E) + saiResult2(B, A, K, F);
                    if (r > 0)      { p11 = A; p10 = mix11(A, B); p01 = mix11(A, C); }
                    else if (r < 0) { p11 = B; p10 = mix11(A, B); p01 = mix11(B, C); }
                    else            { p11 = mix11(A, B); p10 = mix11(A, B); p01 = mix11(A, C); }
                }
            } else {
                if (A == C && A == F && B != E && B == J) p11 = A;
                else if (B == D && B == E && A != F && A == I) p11 = B;
                else p11 = qMix(A, B, C, D);

                if ((A == B && A == K && B != J && B == F) || (A == B && A == Hc && A != C && A == M)) p10 = A;
                else if (B == C && B == E && A != I && A == F) p10 = B;
                else p10 = mix11(A, B);

                if ((A == C && A == G && C != Hc && C == D) || (A == C && A == F && A != B && A == J)) p01 = A;
                else if (B == C && C == Hc && A != G && A == D) p01 = C;
                else p01 = mix11(A, C);
                (void)N; (void)O;
            }
            d0[x * 2]     = p00;
            d0[x * 2 + 1] = p10;
            d1[x * 2]     = p01;
            d1[x * 2 + 1] = p11;
        }
    }
}

// ---------- 9. FXAA (CPU Luma-guided Edge Anti-Aliasing) ----------
static inline int fxaaLuma(quint16 c) {
    return ((c >> 11) & 0x1F) * 2 + ((c >> 5) & 0x3F) * 2 + (c & 0x1F);
}

static void filterFxaa(const char* src, unsigned w, unsigned h, size_t pitch, QImage& dst) {
    const int W = (int)w, H = (int)h;
    ensureRgb16(dst, w, h);
    for (int y = 0; y < H; ++y) {
        const quint16* rM = (const quint16*)(src + (size_t)(y > 0 ? y - 1 : 0) * pitch);
        const quint16* r0 = (const quint16*)(src + (size_t)y * pitch);
        const quint16* rP = (const quint16*)(src + (size_t)(y + 1 < H ? y + 1 : H - 1) * pitch);
        quint16* out = (quint16*)dst.scanLine(y);
        for (int x = 0; x < W; ++x) {
            int xm = x > 0 ? x - 1 : 0;
            int xp = x + 1 < W ? x + 1 : W - 1;
            quint16 cM = r0[x];
            quint16 cN = rM[x], cS = rP[x], cW = r0[xm], cE = r0[xp];
            int lM = fxaaLuma(cM);
            int lN = fxaaLuma(cN), lS = fxaaLuma(cS), lW = fxaaLuma(cW), lE = fxaaLuma(cE);
            int lMin = lM, lMax = lM;
            if (lN < lMin) lMin = lN; if (lN > lMax) lMax = lN;
            if (lS < lMin) lMin = lS; if (lS > lMax) lMax = lS;
            if (lW < lMin) lMin = lW; if (lW > lMax) lMax = lW;
            if (lE < lMin) lMin = lE; if (lE > lMax) lMax = lE;
            int range = lMax - lMin;
            int thresh = lMax >> 3;
            if (thresh < 14) thresh = 14;
            if (range < thresh) {
                out[x] = cM;
                continue;
            }
            int lNW = fxaaLuma(rM[xm]), lNE = fxaaLuma(rM[xp]);
            int lSW = fxaaLuma(rP[xm]), lSE = fxaaLuma(rP[xp]);
            int gradH = iabs((lNW + lNE) - (lSW + lSE));
            int gradV = iabs((lNW + lSW) - (lNE + lSE));
            quint16 edgeAvg = (gradH >= gradV) ? mix11(cN, cS) : mix11(cW, cE);
            out[x] = (range > thresh * 2) ? mix11(cM, edgeAvg) : mix31(cM, edgeAvg);
        }
    }
}

// ---------- 10. Scanlines (CRT 50% scanline mask) ----------
static void filterScanlines(const char* src, unsigned w, unsigned h, size_t pitch, QImage& dst) {
    if (w <= 320 && h <= 240) {
        const unsigned dw = w * 2, dh = h * 2;
        ensureRgb16(dst, dw, dh);
        for (unsigned y = 0; y < h; ++y) {
            const quint16* s = (const quint16*)(src + (size_t)y * pitch);
            quint32* d0 = (quint32*)dst.scanLine(y * 2);
            quint32* d1 = (quint32*)dst.scanLine(y * 2 + 1);
            for (unsigned x = 0; x < w; ++x) {
                quint32 px = s[x];
                quint32 dim = (px >> 1) & 0x7BEFu;
                d0[x] = px | (px << 16);
                d1[x] = dim | (dim << 16);
            }
        }
    } else {
        ensureRgb16(dst, w, h);
        for (unsigned y = 0; y < h; ++y) {
            const quint16* s = (const quint16*)(src + (size_t)y * pitch);
            quint16* d = (quint16*)dst.scanLine(y);
            if ((y & 1) == 0) {
                memcpy(d, s, (size_t)w * 2);
            } else {
                for (unsigned x = 0; x < w; ++x) d[x] = (quint16)((s[x] >> 1) & 0x7BEFu);
            }
        }
    }
}

// ---------- 11. Vivid (saturasi & kontras warna tinggi) ----------
static void filterVivid(const char* src, unsigned w, unsigned h, size_t pitch, QImage& dst) {
    ensureRgb16(dst, w, h);
    for (unsigned y = 0; y < h; ++y) {
        const quint16* s = (const quint16*)(src + (size_t)y * pitch);
        quint16* d = (quint16*)dst.scanLine(y);
        for (unsigned x = 0; x < w; ++x) {
            quint16 px = s[x];
            int r = (px >> 11) & 0x1F;
            int g = (px >> 6)  & 0x1F; // normalisasi G ke 0..31 untuk perhitungan luma
            int b = px & 0x1F;
            int luma = (r * 2 + g * 5 + b) >> 3;
            int r2 = iclamp(luma + (((r - luma) * 22) >> 4), 0, 31);
            int g2 = iclamp(((luma + (((g - luma) * 22) >> 4)) << 1) | ((px >> 5) & 1), 0, 63);
            int b2 = iclamp(luma + (((b - luma) * 22) >> 4), 0, 31);
            d[x] = (quint16)((r2 << 11) | (g2 << 5) | b2);
        }
    }
}

void applyVideoFilter(const quint16* src, unsigned w, unsigned h, size_t pitch, int filter, QImage& dst) {
    const char* raw = (const char*)src;
    switch (filter) {
    case VF_NONE:       filterNone(raw, w, h, pitch, dst); break;
    case VF_SCALE2X:    filterScale2x(raw, w, h, pitch, dst); break;
    case VF_SCALE3X:    filterScale3x(raw, w, h, pitch, dst); break;
    case VF_HQ2X:       filterHq2x(raw, w, h, pitch, dst); break;
    case VF_HQ4X:       filterHq4x(raw, w, h, pitch, dst); break;
    case VF_XBRZ2X:     filterXbrz2x(raw, w, h, pitch, dst); break;
    case VF_XBRZ3X:     filterXbrz3x(raw, w, h, pitch, dst); break;
    case VF_SUPER2XSAI: filterSuper2xSaI(raw, w, h, pitch, dst); break;
    case VF_FXAA:       filterFxaa(raw, w, h, pitch, dst); break;
    case VF_SCANLINES:  filterScanlines(raw, w, h, pitch, dst); break;
    case VF_VIVID:      filterVivid(raw, w, h, pitch, dst); break;
    case VF_NEAREST:
    default:            filterNearest(raw, w, h, pitch, dst); break;
    }
}
