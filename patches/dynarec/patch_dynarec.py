#!/usr/bin/env python3
"""Tambal source PCSX-ReARMed (new_dynarec/ari64) agar berjalan di Symbian^3 (Nokia E6, ARM11).
Idempotent: aman dijalankan berulang. Pemakaian: python patch_dynarec.py vendor/pcsx_rearmed"""
import re
import sys
from pathlib import Path

root = Path(sys.argv[1] if len(sys.argv) > 1 else "vendor/pcsx_rearmed")
nd = root / "libpcsxcore" / "new_dynarec"
MARK = "NPSX_SYMBIAN_JIT"

def edit(path, pairs):
    src = path.read_text(encoding="utf-8")
    if MARK in src:
        print(path.name, "sudah ditambal"); return
    for old, new in pairs:
        if old not in src:
            raise SystemExit("%s: pola tidak ditemukan:\n%s" % (path.name, old))
        src = src.replace(old, new, 1)
    path.write_text(src, encoding="utf-8")
    print(path.name, "ditambal")

# 1) konfigurasi: tc dialokasikan dinamis (RChunk), tanpa hack Cortex-A8 (E6 = ARM1176)
edit(nd / "new_dynarec_config.h", [
    ("#define CORTEX_A8_BRANCH_PREDICTION_HACK 1",
     "#if !defined(__SYMBIAN32__)\n#define CORTEX_A8_BRANCH_PREDICTION_HACK 1\n#endif"),
    ("#if defined(_3DS)\n#define NDRC_CACHE_FLUSH_ALL 1\n#endif",
     "#if defined(_3DS)\n#define NDRC_CACHE_FLUSH_ALL 1\n#endif\n"
     "/* NPSX_SYMBIAN_JIT */\n#if defined(__SYMBIAN32__)\n#define BASE_ADDR_DYNAMIC 1\n#endif"),
])

# 2) translation cache 4 MB (bukan 16 MB) supaya muat di RAM E6
edit(nd / "assem_arm.h", [
    ("#define TARGET_SIZE_2 24 // 2^24 = 16 megabytes",
     "/* NPSX_SYMBIAN_JIT */\n#ifdef __SYMBIAN32__\n#define TARGET_SIZE_2 22 // 4 megabytes\n#else\n"
     "#define TARGET_SIZE_2 24 // 2^24 = 16 megabytes\n#endif"),
])

# 3) alokasi/flush lewat RChunk
edit(nd / "new_dynarec.c", [
    ("#include <unistd.h>\n#ifdef __MACH__",
     "#include <unistd.h>\n/* NPSX_SYMBIAN_JIT */\n#ifdef __SYMBIAN32__\n"
     "extern void *npsx_jit_alloc(unsigned size);\nextern void npsx_jit_free(void *p);\n"
     "extern void npsx_jit_flush(void *start, void *end);\n#endif\n#ifdef __MACH__"),
    ("  #elif defined(VITA)\n  sceKernelSyncVMDomain(sceBlock, start, len);",
     "  #elif defined(__SYMBIAN32__)\n  npsx_jit_flush(start, end);\n"
     "  #elif defined(VITA)\n  sceKernelSyncVMDomain(sceBlock, start, len);"),
    ("  #elif defined(_MSC_VER)\n  ndrc = VirtualAlloc(",
     "  #elif defined(__SYMBIAN32__)\n  ndrc = (struct ndrc_mem *)npsx_jit_alloc(sizeof(*ndrc));\n"
     "  if (ndrc == NULL) {\n    SysPrintf(\"npsx_jit_alloc failed\\n\");\n    abort();\n  }\n"
     "  #elif defined(_MSC_VER)\n  ndrc = VirtualAlloc("),
    ("  #elif defined(HAVE_LIBNX)\n  jitClose(&g_jit);",
     "  #elif defined(__SYMBIAN32__)\n  npsx_jit_free(ndrc);\n  ndrc = NULL;\n"
     "  #elif defined(HAVE_LIBNX)\n  jitClose(&g_jit);"),
    # cabang langsung ke linkage (new_dyna_leave / jump_to_new_pc) jauh >32 MB dari TC di Symbian:
    # pakai bentuk "cabang kebalikan melompati satu instruksi + far jump" seperti arm64
    ("    #ifdef __aarch64__\n    emit_jeq(out + 4*2);\n    emit_far_jump(new_dyna_leave);",
     "    #if defined(__aarch64__) || defined(__SYMBIAN32__)\n    emit_jeq(out + 4*2);\n    emit_far_jump(new_dyna_leave);"),
    ("    #ifdef __aarch64__\n    emit_jl(out + 4*2);\n    emit_far_jump(new_dyna_leave);",
     "    #if defined(__aarch64__) || defined(__SYMBIAN32__)\n    emit_jl(out + 4*2);\n    emit_far_jump(new_dyna_leave);"),
    ("    #ifdef __aarch64__\n    emit_jeq(out + 4*2);\n    emit_far_jump(jump_to_new_pc);",
     "    #if defined(__aarch64__) || defined(__SYMBIAN32__)\n    emit_jeq(out + 4*2);\n    emit_far_jump(jump_to_new_pc);"),
    ("static int noinline new_recompile_block(u_int addr)\n{\n",
     "static int noinline new_recompile_block(u_int addr)\n{\n"
     "  { static int npsx_n; if (npsx_n < 12) SysPrintf(\"recompile #%d @%08x\\n\", ++npsx_n, addr); }\n"),
    ("#if defined(_SC_PAGESIZE) && !defined(HAVE_LIBNX)",
     "#if defined(_SC_PAGESIZE) && !defined(HAVE_LIBNX) && !defined(__SYMBIAN32__)"),
])

# 4) assem_arm.c: cabang di luar jangkauan +-32 MB dialihkan lewat veneer (symbian_jit.cpp)
def hook(path, regex, body, required):
    src = path.read_text(encoding="utf-8")
    name = body.split("/*")[1].split("*/")[0].strip()
    if name in src:
        print(path.name, name, "sudah ditambal"); return
    m = re.search(regex, src)
    if not m:
        if required:
            raise SystemExit("%s: fungsi %s tidak ditemukan" % (path.name, name))
        print("peringatan:", name, "dilewati"); return
    src = src[:m.end()] + body % m.groupdict() + src[m.end():]
    path.write_text(src, encoding="utf-8")
    print(path.name, name, "ditambal")

VENEER = ("\n#ifdef __SYMBIAN32__\n  { /* %(tag)s */\n"
          "    extern const void *npsx_veneer(const void *, const void *);\n"
          "    %%(t)s = (__typeof__(%%(t)s))npsx_veneer((const void *)%%(t)s, (const void *)%(from)s);\n"
          "  }\n#endif\n")

hook(nd / "assem_arm.c",
     r"static\s+[\w ]+?\bgenjmp\s*\([^)]*?\b(?P<t>\w+)\s*\)\s*\{",
     VENEER % {"tag": "NPSX_VENEER_GENJMP", "from": "out"}, True)
