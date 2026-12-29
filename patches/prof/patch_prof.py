#!/usr/bin/env python3
"""Sisipkan pencatat waktu GPU (gpu_unai) dan SPU (dfsound) ke core. Idempotent.
Bila fungsi tidak ditemukan hanya memberi peringatan (waktunya ikut terhitung di 'cpu')."""
import re, sys
from pathlib import Path

root = Path(sys.argv[1] if len(sys.argv) > 1 else "vendor/pcsx_rearmed")
HEAD = """/* NPSX_PROF */
#ifdef __SYMBIAN32__
#ifdef __cplusplus
extern "C" {
#endif
struct npsx_prof_mark { int id; unsigned t0; };
unsigned npsx_prof_enter(void);
void npsx_prof_leave(struct npsx_prof_mark *m);
#ifdef __cplusplus
}
#endif
#define NPSX_PROF(n) struct npsx_prof_mark npsx_pm __attribute__((cleanup(npsx_prof_leave))) = { n, npsx_prof_enter() };
#else
#define NPSX_PROF(n)
#endif
"""

def patch(rel, func, ident):
    p = root / rel
    if not p.exists():
        print("PERINGATAN: tidak ada", p); return
    src = p.read_text(encoding="utf-8")
    if "NPSX_PROF" in src:
        print(rel, "sudah ditambal"); return
    # definisi (bukan prototipe/panggilan): tipe di awal baris, lalu nama(...) {
    m = re.search(r"^[A-Za-z_][\w \t\*]*\b%s\s*\([^;{)]*\)\s*\{" % func, src, re.M)
    if not m:
        print("PERINGATAN: fungsi", func, "tidak ditemukan di", rel); return
    src = HEAD + src[:m.end()] + "\n  NPSX_PROF(%d)" % ident + src[m.end():]
    p.write_text(src, encoding="utf-8")
    print(rel, "ditambal:", func)

patch("plugins/gpu_unai/gpulib_if.cpp", "renderer_do_cmd_list", 1)
patch("plugins/dfsound/spu.c", "do_samples", 2)
