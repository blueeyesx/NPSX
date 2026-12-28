# Mode "3D / Polygon: Setengah" untuk gpu_unai: poligon digambar tiap 2 baris lalu disalin ke baris bawahnya.
# Sprite dan persegi (HUD/teks umumnya) tidak disentuh.
import re, sys
from pathlib import Path

HELPER = r'''
/* NPSX: low-res poligon */
extern "C" { int npsx_poly_half = 0; }
static int npsx_cl = -1, npsx_cx, npsx_cn;
static u16 npsx_pre[1024], npsx_bak[1024];

static inline bool npsx_before(void *dst, int n)
{
	if (!npsx_poly_half || n <= 0 || n > 1024) return true;
	u16 *d = (u16 *)dst;
	int off = d - (u16 *)gpu_unai.vram, line = off >> 10, x = off & 1023;
	if (line == npsx_cl) {
		npsx_cl = -1;
		if (x >= npsx_cx && x + n <= npsx_cx + npsx_cn) return false;  /* sudah tersalin */
		memcpy((u16 *)gpu_unai.vram + (line << 10) + npsx_cx, npsx_bak, npsx_cn * 2);
	}
	memcpy(npsx_pre, d, n * 2);
	return true;
}

static inline void npsx_after(void *dst, int n)
{
	if (!npsx_poly_half || n <= 0 || n > 1024 || gpu_unai.inn.ilace_mask) return;
	u16 *d = (u16 *)dst;
	int off = d - (u16 *)gpu_unai.vram, line = off >> 10;
	if (line + 1 >= (int)gpu_unai.DrawingArea[3]) return;
	memcpy(npsx_bak, d + 1024, n * 2);
	for (int i = 0; i < n; i++)
		if (d[i] != npsx_pre[i]) d[1024 + i] = d[i];
	npsx_cl = line + 1; npsx_cx = off & 1023; npsx_cn = n;
}
'''

p = Path(sys.argv[1]) / "plugins/gpu_unai/gpu_raster_polygon.h"
s = p.read_text(encoding="utf-8")
if "npsx_poly_half" in s:
    print("patch poly: sudah diterapkan"); sys.exit(0)

call = re.compile(r'^([ \t]*)gpuPolySpanDriver\(\s*gpu_unai\s*,\s*([^,;]+?)\s*,\s*([^,;]+?)\s*((?:,\s*\w+\s*)?)\);', re.M)
def wrap(m):
    ind, dst, n, extra = m.groups()
    return "%sif (npsx_before(%s, %s)) {\n%s\tgpuPolySpanDriver(gpu_unai, %s, %s%s);\n%s\tnpsx_after(%s, %s);\n%s}" % (
        ind, dst, n, ind, dst, n, extra, ind, dst, n, ind)
s, calls = call.subn(wrap, s)
# tiap segitiga baru: lupakan baris salinan milik segitiga sebelumnya
s, resets = re.subn(r'^([ \t]*)((?:le16_t|u16)\s*\*\s*PixelBase\s*=[^;]+;)', r'\1\2\n\1npsx_cl = -1;', s, flags=re.M)
m = re.search(r'^(template|static|void|gpuDrawPoly|/\*-)', s, re.M)
if not calls or not resets or not m:
    sys.exit("patch poly GAGAL: calls=%d resets=%d (versi gpu_unai berbeda)" % (calls, resets))
s = s[:m.start()] + HELPER + "\n" + s[m.start():]
p.write_text(s, encoding="utf-8")
# Core memakai PARTIAL_LINKING: simbol yang tidak terdaftar di sini disembunyikan objcopy
ext = Path(sys.argv[1]) / "frontend/libretro-extern"
t = ext.read_text(encoding="utf-8")
if "npsx_poly_half" not in t.split():
    ext.write_text(t.rstrip("\n") + "\nnpsx_poly_half\n", encoding="utf-8", newline="\n")
print("patch poly v6 OK: %d span, %d awal segitiga, simbol npsx_poly_half terdaftar" % (calls, resets))
