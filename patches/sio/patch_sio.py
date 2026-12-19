#!/usr/bin/env python3
"""Tambal jeda interrupt SIO (pad/memcard) PCSX-ReARMed agar ikut CPU Clock PSX.

Masalah: SIO_CYCLES tetap 535 siklus PSX per byte. Pada CPU Clock rendah (< 35%)
setiap instruksi dihitung lebih mahal, sehingga handler interrupt pad di game berat
(mis. Twisted Metal 2) kehabisan instruksi sebelum byte berikutnya datang -> data
pad rusak (tombol mati, arah kanan tertekan terus).
Perbaikan: di bawah 35% (cycle_multiplier > 285) jeda SIO diperpanjang sebanding,
sehingga jumlah instruksi per byte sama seperti di 35%. Di 35% ke atas tidak berubah.

Idempotent. Pemakaian: python patch_sio.py vendor/pcsx_rearmed"""
import sys
from pathlib import Path

root = Path(sys.argv[1] if len(sys.argv) > 1 else "vendor/pcsx_rearmed")
path = root / "libpcsxcore" / "sio.c"
MARK = "NPSX_SIO_SCALE"

src = path.read_text(encoding="utf-8")
if MARK in src:
    print(path.name, "sudah ditambal")
    sys.exit(0)

old = "#define SIO_CYCLES\t\t535\n"
if old not in src:
    raise SystemExit("%s: pola SIO_CYCLES tidak ditemukan" % path.name)

new = """/* NPSX_SIO_SCALE: jeda SIO mengikuti CPU Clock PSX (lihat patches/sio/patch_sio.py) */
#define SIO_CYCLES_BASE\t\t535
#define SIO_MULT_REF\t\t285   /* cycle_multiplier di CPU Clock 35% (10000/35) */
#define SIO_CYCLES_MAX\t\t3000
static int npsx_sio_cycles(void)
{
\tint m = Config.cycle_multiplier_override
\t\t&& Config.cycle_multiplier == CYCLE_MULT_DEFAULT
\t\t? Config.cycle_multiplier_override : Config.cycle_multiplier;
\tint c = SIO_CYCLES_BASE;
\tif (m > SIO_MULT_REF) {
\t\tc = (int)((long long)SIO_CYCLES_BASE * m / SIO_MULT_REF);
\t\tif (c > SIO_CYCLES_MAX)
\t\t\tc = SIO_CYCLES_MAX;
\t}
\treturn c;
}
#define SIO_CYCLES\t\tnpsx_sio_cycles()
"""
path.write_text(src.replace(old, new, 1), encoding="utf-8")
print(path.name, "ditambal")
