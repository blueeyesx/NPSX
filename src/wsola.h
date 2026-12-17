// Time-stretch WSOLA (pitch tetap) untuk audio stereo 16-bit. Murni C++ integer, tanpa Qt/Symbian,
// jadi bisa diuji di PC. Dipakai oleh symbian_audio.cpp saat Menu > Audio > Time-stretch = ON.
//
// Cara kerja: input dipotong jadi segmen 2*Hs frame, tiap segmen disambung dengan crossfade linear
// sepanjang Hs frame ke "kelanjutan alami" segmen sebelumnya. Titik awal segmen digeser sampai +-Tol
// frame ke posisi yang gelombangnya paling mirip (AMDF), sehingga sambungan tidak terdengar.
// Output selalu Hs frame per langkah; input maju Hs*ratio frame per langkah (ratio = step/65536).
// ratio < 1 -> suara direntangkan (lebih lambat, nada sama), ratio > 1 -> dimampatkan.
#ifndef NPSX_WSOLA_H
#define NPSX_WSOLA_H
#include <string.h>

class Wsola
{
public:
    enum { Hs = 384, Tol = 96, Cap = 4096, Dec = 4 };

    Wsola() { for (int i = 0; i < Hs; i++) fade[i] = (unsigned short)((i * 65536) / Hs); reset(); }

    void reset() { end = 0; started = false; segPos = 0; nomFx = 0; }

    // Tambah frame input (L,R,L,R...). Mengembalikan jumlah frame yang tidak muat (dibuang).
    int feed(const short* in, int frames)
    {
        int room = Cap - end, lost = 0;
        if (frames > room) { lost = frames - room; frames = room; }
        if (frames > 0) { memcpy(buf + end * 2, in, frames * 4); end += frames; }
        return lost;
    }

    // Hasilkan satu langkah (Hs frame) ke out[Hs*2]. step = frame input per frame output, 16.16.
    // Mengembalikan Hs bila ada output, 0 bila data input belum cukup.
    int pull(unsigned step, short* out)
    {
        if (!started) {
            if (end < 2 * Hs) return 0;
            memcpy(out, buf, Hs * 4);
            started = true; segPos = 0; nomFx = 0;
            return Hs;
        }
        const int nomNext = nomFx + (int)((long long)Hs * step);
        const int nomI = nomNext >> 16;
        int lo = nomI - Tol; if (lo < 0) lo = 0;
        const int hi = nomI + Tol;
        if (hi + Hs > end || segPos + 2 * Hs > end) return 0;

        const short* tpl = buf + (segPos + Hs) * 2;           // kelanjutan alami segmen sebelumnya
        int tm[Hs / Dec];
        for (int j = 0; j < Hs / Dec; j++) tm[j] = (tpl[j * Dec * 2] + tpl[j * Dec * 2 + 1]) >> 1;

        int best = nomI < lo ? lo : nomI;                      // titik tengah dicoba dulu (menang bila seri)
        int bestCost = cost(best, tm, 0x7fffffff);
        for (int c = lo; c <= hi; c += 2) {
            int k = cost(c, tm, bestCost);
            if (k < bestCost) { bestCost = k; best = c; }
        }

        const short* seg = buf + best * 2;
        for (int i = 0; i < Hs; i++) {
            const int w = fade[i], iw = 65536 - w;
            out[i * 2]     = (short)((tpl[i * 2]     * iw + seg[i * 2]     * w) >> 16);
            out[i * 2 + 1] = (short)((tpl[i * 2 + 1] * iw + seg[i * 2 + 1] * w) >> 16);
        }
        segPos = best; nomFx = nomNext;

        const int d = (nomFx >> 16) - Tol;                     // buang input yang tidak akan dipakai lagi
        if (d > 0) {
            memmove(buf, buf + d * 2, (end - d) * 4);
            end -= d; segPos -= d; nomFx -= d << 16;
        }
        return Hs;
    }

private:
    int cost(int c, const int* tm, int limit) const
    {
        const short* p = buf + c * 2;
        int s = 0;
        for (int j = 0; j < Hs / Dec; j++) {
            int d = ((p[j * Dec * 2] + p[j * Dec * 2 + 1]) >> 1) - tm[j];
            s += d < 0 ? -d : d;
            if (s >= limit) return s;
        }
        return s;
    }

    short buf[Cap * 2];
    unsigned short fade[Hs];
    int end, segPos, nomFx;
    bool started;
};

#endif
