// Memori eksekusi untuk dynarec ari64 (PCSX-ReARMed) di Symbian^3 (Nokia E6).
// Symbian tidak punya mmap(PROT_EXEC): kode hasil JIT harus ada di RChunk "code chunk"
// (RChunk::CreateLocalCode) dan cache instruksi harus disinkronkan lewat User::IMB_Range.
// Chunk dibuat sekali dan dipakai ulang (toggle dynarec on/off tidak membuat chunk baru).
#include <e32std.h>
#include <string.h>

static RChunk g_chunk;
static TUint8* g_base = 0;
static TInt g_size = 0;

extern "C" {

// Siapkan chunk kode sebesar `size` byte. Mengembalikan alamat dasar, atau 0 bila gagal.
void* npsx_jit_alloc(unsigned size)
{
    if (g_base) {
        if ((TInt)size > g_size) return 0;
        memset(g_base, 0, g_size);              // alokasi ulang: mulai dari kondisi bersih
        User::IMB_Range(g_base, g_base + g_size);
        return g_base;
    }
    TInt sz = ((TInt)size + 0xFFF) & ~0xFFF;    // bulatkan ke halaman 4K
    if (g_chunk.CreateLocalCode(sz, sz) != KErrNone)
        return 0;
    g_base = g_chunk.Base();
    g_size = sz;
    return g_base;
}

// Dipanggil saat dynarec dimatikan: chunk sengaja dipertahankan sampai npsx_jit_shutdown().
void npsx_jit_free(void*) {}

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
