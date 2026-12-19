# NPSX oleh NRetro — emulator PS1 untuk Nokia E6 (Symbian Anna)

Core: PCSX-ReARMed (libretro, di-link statis). Frontend: Qt 4.7 (Nokia Qt SDK 1.2).

## Isi
- `patches/symbian-platform.patch.txt` — blok `platform=symbian` untuk `Makefile.libretro` (turunan target 3DS/ARM11).
- `src/core.*` — host libretro (video RGB565, audio QAudioOutput, input, opsi core ringan).
- `src/coverflow.*` — menu utama cover-flow (swipe/ketuk; kiri/kanan + Select; Backspace = keluar).
- `src/emuwidget.*` — layar game: tombol fisik + overlay multitouch; Backspace = kembali ke menu; Tab = sembunyikan overlay.
- `src/filters.*` — filter video software (Menu > Video > Filter): None, Nearest-neighbor, Scanlines, Scanlines Vivid, Vivid, Super 2xSaI, Scale2x, Scale3x, HQ2X, HQ4X, xBRZ 2x, xBRZ 3x, Grayscale, FXAA. Tanpa Qt, bisa diuji di PC. Filter aktif = core memberi frame asli (RGB32, resolusi PSX); frame diproses sekali per frame lalu di-cache.
- `src/symbian_jit.cpp` — memori eksekusi dynarec: `RChunk::CreateLocalCode` + `User::IMB_Range` (flush cache).
- `patches/dynarec/patch_dynarec.py` — menambal `new_dynarec` (ari64): alokasi TC lewat RChunk (4 MB), flush cache, tanpa hack Cortex-A8.
- `src/library.*` — pindai `.cue/.bin/.iso/.img/.chd/.pbp`; cover = `nama.jpg/png` di folder yang sama.

## Cara build (di PC)
1. Pakai tree `pcsx_rearmed-libretro-devbuild.zip` (folder `deps/` di zip *master* kosong).
2. Tempel patch ke `Makefile.libretro`, lalu `make -f Makefile.libretro platform=symbian`
   dengan toolchain GCCE/GNU ARM untuk Symbian. Salin hasil `.a` ke `core/` dan `libretro.h` ke `core/include/`.
3. Buka `NPSX.pro` di Qt Creator (Nokia Qt SDK), target Symbian Device, build → `.sis`, tanda tangan sendiri.
4. Taruh BIOS (`scph1001.bin` dst.) di `E:\PS1\bios`, game di `E:\PS1\`.

## Belum diuji / risiko (jujur)
- Saya tidak bisa mengompilasi untuk Symbian di sini (tanpa SDK/jaringan). Kode belum pernah dijalankan di perangkat.
- GCCE bawaan SDK Symbian sangat lama; source PCSX-ReARMed butuh C99/GCC modern. Kemungkinan perlu toolchain ARM GCC lebih baru + linker Symbian, atau tambalan kompatibilitas.
- Dynarec (`ari64`) sekarang memakai `RChunk::CreateLocalCode` (4 MB translation cache) lewat `patch_dynarec.py`. **Belum pernah dijalankan di perangkat.** Bila chunk gagal dibuat, menu menampilkan "Dynarec CPU: tidak tersedia" dan core jatuh ke interpreter. Toggle: Menu > Video > Dynarec CPU. Jika game crash/hang di awal, matikan Dynarec dulu untuk membandingkan.
- ARM11 680 MHz tanpa NEON: banyak game 3D tidak akan penuh kecepatan; game 2D ringan paling realistis.
- Pastikan opsi di `core.cpp` sesuai nama di `frontend/libretro_core_options.h`.

## Build otomatis (GitHub Actions)
`.github/workflows/build.yml` memasang Qt SDK 1.2.1 dan GCCE 4.6.3 (cache), menambal dan membangun core,
lalu membangun NPSX menjadi `.sis` (artifact). Taruh tree `pcsx_rearmed-libretro-devbuild` di folder `pcsx_rearmed/` pada repo.
Belum pernah dijalankan: instalasi senyap Qt SDK (`.github/ci/qtsdk-install.qs`) dan path SDK di langkah "Set PATH" paling mungkin perlu disesuaikan.

## Filter video
- Pilih di Menu > Video > Filter (kiri/kanan, atau ketuk sisi kiri baris = sebelumnya, ketuk lainnya = berikutnya).
- Filter pembesar (Scale/HQ/xBRZ/SAI) menghasilkan 2x/3x/4x lalu dikecilkan halus ke layar (3x, 4x). Untuk sumber besar (mode hi-res PSX) skala otomatis diturunkan.
- HQ2X/HQ4X: deteksi pola memakai ambang YUV ala hqx, tetapi aturan campurnya tulisan sendiri (bukan tabel 256 kasus asli); HQ4X = Scale2x lalu HQ 2x.
- xBRZ: implementasi ulang dengan jarak warna bilangan bulat (hasil mirip, tidak persis bit-per-bit dengan xBRZ asli). FXAA: pendekatan CPU ringan tanpa pencarian ujung tepi.
- Belum diukur di perangkat: HQ4X, xBRZ, SAI dan FXAA menambah beban CPU ARM11 per frame; pakai Frameskip bila FPS turun.

## Audio: Time-stretch
- Menu > Audio > Time-stretch (WSOLA) (ON/OFF, kiri/kanan atau ketuk). Default ON.
- Saat emulasi lebih lambat dari 60 FPS, antrean audio menipis dan memicu kresek. Rate control menjaga isi antrean ±100 ms dengan memperlambat/mempercepat output sedikit.
- ON: WSOLA (`src/wsola.h`) — suara direntangkan tanpa mengubah nada, sambungan dicari di titik gelombang yang mirip lalu di-crossfade. Murni integer, ±1% CPU.
- OFF: resampler linear — tanpa celah, tetapi nada ikut turun sedikit saat emulasi melambat.
- Batas peregangan 25% (`KMaxStretch`). Di bawah ±45 FPS emulator terlalu lambat untuk ditutup audio saja; gunakan frameskip/Dynarec.

## Varian S60 3rd Edition FP1/FP2 (`CONFIG+=s60v3`)
- Perangkat: E72, C5-00 (FP2), N86 (FP2), N95 8GB, N82 (FP1). UI Qt tetap sama; hanya input/orientasi/ukuran bawaan yang menyesuaikan.
- Syarat: S60 3rd Ed FP2 SDK + **Qt 4.6.3** (Qt 4.7 tidak ada untuk S60 3rd) + Open C/C++. Pre-FP1 (N73, S60 3.0) tidak didukung Qt, jadi tidak bisa memakai frontend ini.
- Core: `patches/symbian-s60v3.patch.txt` (platform `symbian_s60v3`: ARMv6, float soft). Workflow: `.github/workflows/build-s60v3.yml` (butuh variabel repo `S60V3_SDK_URL`).
- Tampilan bawaan di varian ini: "1:1 (16-bit)" = 320x240 asli; tombol layar mati (tanpa layar sentuh). Keypad: 5=Silang, 6=Bulat, 4=Kotak, 8=Segitiga, 1/3=L1/R1, 7/9=L2/R2, *=Select, #/0=Start; C/Backspace, Menu, atau softkey = menu pause.
- Menu > Video > **Orientasi**: Auto, Landscape, Portrait, Landscape Terbalik, Portrait Terbalik. Auto/Landscape/Portrait dikunci oleh platform; mode Terbalik diputar 180° lewat perangkat lunak (panah arah dan sentuhan ikut dibalik).
- Belum diuji: tidak ada SDK/perangkat di sini. Risiko: tumpukan 1 MB (`EPOCSTACKSIZE`) mungkin ditolak S60v3; VFP dimatikan (soft-float); `RChunk::CreateLocalCode` untuk dynarec di model memori S60 3rd belum terbukti; kecepatan ARM11 332-434 MHz (N95/N82/N86) jauh di bawah E6 (680 MHz).
