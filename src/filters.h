#pragma once
// Filter video NPSX (software, tanpa Qt, C++98 agar cocok dengan GCCE 4.6.3).
// Semua piksel format 0xAARRGGBB (QImage::Format_RGB32).

enum {
    // urutan ini = urutan di menu
    FLT_NONE = 0, FLT_NEAREST, FLT_SCANLINES, FLT_SCANLINES_VIVID, FLT_VIVID,
    FLT_SAI2X, FLT_SCALE2X, FLT_SCALE3X, FLT_HQ2X, FLT_HQ4X,
    FLT_XBRZ2X, FLT_XBRZ3X, FLT_GRAY, FLT_FXAA,
    FLT_COUNT
};

const char* fltName(int f);

// Menentukan filter efektif dan ukuran keluaran.
// tw/th = ukuran target di layar (dipakai FXAA). Bila sumber terlalu besar
// (mis. mode hi-res 640x480), filter diturunkan ke skala lebih kecil agar
// memori & CPU tidak meledak. Mengembalikan id filter efektif.
int  fltPlan(int f, int sw, int sh, int tw, int th, int* ow, int* oh);

// true bila hasil filter berupa pembesaran piksel-art yang perlu dihaluskan
// saat diperkecil ke layar (3x/4x). Scanlines/Gray/Vivid/FXAA = false.
bool fltSmooth(int eff);

// Jalankan filter. stride dalam satuan piksel (bukan byte).
void fltRun(int eff, const unsigned* src, int sstride, int sw, int sh,
            unsigned* dst, int dstride, int ow, int oh);
