#pragma once
// Pencatat waktu per frame. Hasil ditulis ke E:\PS1\npsx.log (baris "PROF") tiap 120 frame emulasi.
enum { PROF_RUN = 0, PROF_GPU, PROF_SPU, PROF_VIDEO, PROF_AUDIO, PROF_DRAW, PROF_SWAP, PROF_N };
extern "C" {
unsigned npsx_prof_enter(void);                 // waktu mulai (tik)
void npsx_prof_add(int id, unsigned t0);
}
void npsx_prof_video(const void* d, unsigned w, unsigned h);   // ukuran & jumlah gambar dari core
void npsx_prof_frame();                          // panggil sekali tiap retro_run
struct ProfScope {
    int id; unsigned t0;
    ProfScope(int i) : id(i), t0(npsx_prof_enter()) {}
    ~ProfScope() { npsx_prof_add(id, t0); }
};
