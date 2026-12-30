set -euo pipefail
cd "$1"
export GITHUB_WORKSPACE="$1"
python3 - <<'PY'
from pathlib import Path
mk = Path("vendor/pcsx_rearmed/Makefile.libretro")
src = mk.read_text()
patch = Path("patches/symbian-platform.patch.txt").read_text()
block = "\n".join(l for l in patch.splitlines() if not l.lstrip().startswith("#")).strip() + "\n\n"
# N95/N82/E72 = ARM1136 (ARMv6), bukan ARMv6k seperti E6
block = block.replace("armv6k", "armv6").replace("arm1176jzf-s", "arm1136jf-s")
if "else ifeq ($(platform), symbian)" not in src:
    assert "# Xbox 360" in src, "titik sisip tidak ditemukan"
    src = src.replace("# Xbox 360", block + "# Xbox 360", 1)
if "$(OBJDIR)/%.o: %.s\n" not in src:
    src += "\n$(OBJDIR)/%.o: %.s\n\t@mkdir -p $(dir $@)\n\t$(CC) $(CFLAGS) -c -o $@ $<\n"
mk.write_text(src)
PY
python3 patches/dynarec/patch_dynarec.py vendor/pcsx_rearmed
python3 patches/sio/patch_sio.py vendor/pcsx_rearmed
set -o pipefail
cd vendor/pcsx_rearmed
make -k -j4 -f Makefile.libretro platform=symbian \
  SYMBIAN_SDK="${EPOCROOT%/}" NPSX_COMPAT="$GITHUB_WORKSPACE/patches/compat" \
  CC=arm-none-symbianelf-gcc CXX=arm-none-symbianelf-g++ \
  AR=arm-none-symbianelf-ar LD=arm-none-symbianelf-ld 2>&1 | tee "$GITHUB_WORKSPACE/core.log"
