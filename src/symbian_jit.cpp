// Memori eksekusi untuk dynarec ari64 (PCSX-ReARMed) di Symbian^3 (Nokia E6).
// Symbian tidak punya mmap(PROT_EXEC): kode hasil JIT harus ada di RChunk "code chunk"
// (RChunk::CreateLocalCode) dan cache instruksi harus disinkronkan lewat User::IMB_Range.
// Chunk dibuat sekali dan dipakai ulang (toggle dynarec on/off tidak membuat chunk baru).
#include <e32std.h>
#include <string.h>

static RChunk g_chunk;
static TUint8* g_base = 0;
static TInt g_size = 0;

// Veneer: batu loncatan untuk cabang yang jaraknya > +-32 MB (TC di RChunk jauh dari kode .exe).
// Disimpan di satu halaman tambahan setelah translation cache: "ldr pc,[pc,#-4]; .word target".
static const TInt KVeneerBytes = 0x1000;
static TInt g_veneers = 0;

extern "C" {

// Siapkan chunk kode sebesar `size` byte. Mengembalikan alamat dasar, atau 0 bila gagal.
void* npsx_jit_alloc(unsigned size)
{
    if (g_base) {
        if ((TInt)size > g_size) return 0;
        memset(g_base, 0, g_size + KVeneerBytes); // alokasi ulang: mulai dari kondisi bersih
        g_veneers = 0;
        User::IMB_Range(g_base, g_base + g_size);
        return g_base;
    }
    TInt sz = ((TInt)size + 0xFFF) & ~0xFFF;    // bulatkan ke halaman 4K
    if (g_chunk.CreateLocalCode(sz + KVeneerBytes, sz + KVeneerBytes) != KErrNone)
        return 0;
    g_base = g_chunk.Base();
    g_size = sz;
    g_veneers = 0;
    return g_base;
}

// Dipanggil saat dynarec dimatikan: chunk sengaja dipertahankan sampai npsx_jit_shutdown().
void npsx_jit_free(void*) {}

// Kembalikan `target` bila terjangkau dari instruksi di `from`, selain itu alamat veneer-nya.
const void* npsx_veneer(const void* target, const void* from)
{
    // 0..2 = penanda "ditambal nanti" milik genjmp, jangan dibuatkan veneer
    if ((TUint32)target < 3 || !g_base) return target;
    TInt32 diff = (TInt32)((TUint32)target - (TUint32)from - 8u);
    if (diff >= -33554432 && diff < 33554432) return target;

    TUint32* pool = (TUint32*)(g_base + g_size);
    for (TInt i = 0; i < g_veneers; ++i)
        if (pool[i * 2 + 1] == (TUint32)target) return &pool[i * 2];
    if (g_veneers >= KVeneerBytes / 8) return target;  // penuh: biar core melapor

    TUint32* v = &pool[g_veneers++ * 2];
    v[0] = 0xe51ff004;                                  // ldr pc, [pc, #-4]
    v[1] = (TUint32)target;
    User::IMB_Range(v, v + 2);
    return v;
}

// Sinkronkan D-cache -> I-cache untuk kode yang baru ditulis.
void npsx_jit_flush(void* start, void* end)
{
    if (end > start)
        User::IMB_Range(start, end);
}

// Tersedia atau tidak (dipakai frontend sebelum mengaktifkan drc).
int npsx_jit_available(unsigned size) { return npsx_jit_alloc(size) != 0; }

void npsx_jit_shutdown()
{
    if (g_base) { g_chunk.Close(); g_base = 0; g_size = 0; }
}

}
