// Output audio asli Symbian (CMdaAudioOutputStream): volume perangkat bisa dipasang maksimum,
// dan data dikirim per blok tetap dengan pengisian awal supaya tidak kresek saat buffer kosong.
#include <e32std.h>
#include <string.h>
#include <MdaAudioOutputStream.h>
#include <mda/common/audio.h>

namespace {

const int KRing   = 32768;   // antrean PCM
const int KBlock  = 4096;    // ~23 ms stereo 44,1 kHz
const int KSlots  = 4;       // blok yang sedang disalin perangkat
const int KAheadMs = 140;    // batas audio yang sudah diserahkan tapi belum terdengar
const int KPrime  = 3;       // blok minimum sebelum mulai / mulai lagi

class NpsxAudio : public MMdaAudioOutputStreamCallback
{
public:
    CMdaAudioOutputStream* stream;
    TMdaAudioDataSettings settings;
    HBufC8* slot[KSlots];
    bool busy[KSlots];
    unsigned char ring[KRing];
    int head, used, rate, underruns, dropped;
    bool ready, priming, closing;
    TUint32 playEnd;   // perkiraan waktu (ms) saat semua audio yang diserahkan selesai diputar

    NpsxAudio() : stream(0), head(0), used(0), rate(44100), underruns(0), dropped(0),
                  ready(false), priming(true), closing(false), playEnd(0)
    { for (int i = 0; i < KSlots; i++) { slot[i] = 0; busy[i] = false; } }

    int inFlight() const { int n = 0; for (int i = 0; i < KSlots; i++) n += busy[i] ? 1 : 0; return n; }

    static TUint32 nowMs() { return User::NTickCount(); }
    int blockMs() const { return KBlock * 250 / rate; }
    int aheadMs() const { TInt32 d = (TInt32)(playEnd - nowMs()); return d > 0 ? d : 0; }

    void pump()
    {
        if (!ready || closing) return;
        if (priming) {
            if (used < KPrime * KBlock) return;
            priming = false;
        }
        for (int i = 0; i < KSlots && used >= KBlock && aheadMs() < KAheadMs; i++) {
            if (busy[i]) continue;
            TPtr8 p = slot[i]->Des();
            p.SetLength(KBlock);
            TUint8* out = const_cast<TUint8*>(p.Ptr());
            int first = KRing - head; if (first > KBlock) first = KBlock;
            memcpy(out, ring + head, first);
            memcpy(out + first, ring, KBlock - first);
            head = (head + KBlock) % KRing;
            used -= KBlock;
            busy[i] = true;
            playEnd = nowMs() + aheadMs() + blockMs();
            stream->WriteL(*slot[i]);
        }
    }

    void push(const void* data, int bytes)
    {
        int room = (KRing - used) & ~3;
        if (bytes > room) { dropped++; bytes = room; }
        const unsigned char* src = (const unsigned char*)data;
        int tail = (head + used) % KRing;
        int first = KRing - tail; if (first > bytes) first = bytes;
        memcpy(ring + tail, src, first);
        memcpy(ring, src + first, bytes - first);
        used += bytes;
        pump();
    }

    virtual void MaoscOpenComplete(TInt aError)
    {
        if (aError != KErrNone || closing) return;
        TInt r = TMdaAudioDataSettings::ESampleRate44100Hz;
        if (rate == 48000) r = TMdaAudioDataSettings::ESampleRate48000Hz;
        else if (rate == 32000) r = TMdaAudioDataSettings::ESampleRate32000Hz;
        stream->SetAudioPropertiesL(r, TMdaAudioDataSettings::EChannelsStereo);
        stream->SetVolume(stream->MaxVolume());
        ready = true;
        pump();
    }

    virtual void MaoscBufferCopied(TInt aError, const TDesC8& aBuffer)
    {
        for (int i = 0; i < KSlots; i++)
            if (slot[i] && slot[i]->Ptr() == aBuffer.Ptr()) busy[i] = false;
        if (aError == KErrNone) {
            // "Copied" bukan berarti sudah habis diputar; kosong sungguhan dilaporkan PlayComplete.
            pump();
        }
    }

    virtual void MaoscPlayComplete(TInt aError)
    {
        if (closing) return;
        if (aError == KErrUnderflow) underruns++;
        for (int i = 0; i < KSlots; i++) busy[i] = false;
        priming = true;
        playEnd = nowMs();
    }
};

NpsxAudio* g_a = 0;

} // namespace

extern "C" {

void npsx_audio_close()
{
    if (!g_a) return;
    g_a->closing = true;
    if (g_a->stream) { g_a->stream->Stop(); delete g_a->stream; }
    for (int i = 0; i < KSlots; i++) delete g_a->slot[i];
    delete g_a;
    g_a = 0;
}

int npsx_audio_open(int rate)
{
    npsx_audio_close();
    g_a = new NpsxAudio;
    if (!g_a) return 0;
    g_a->rate = rate;
    for (int i = 0; i < KSlots; i++) {
        g_a->slot[i] = HBufC8::New(KBlock);
        if (!g_a->slot[i]) { npsx_audio_close(); return 0; }
    }
    g_a->stream = CMdaAudioOutputStream::NewL(*g_a, EMdaPriorityNormal, EMdaPriorityPreferenceTimeAndQuality);
    g_a->stream->Open(&g_a->settings);
    return 1;
}

void npsx_audio_write(const void* data, int bytes) { if (g_a) g_a->push(data, bytes); }

// isi antrean 0..100 (100 = 100 ms atau lebih, termasuk yang sudah di perangkat), untuk auto-frameskip
int npsx_audio_fill()
{
    if (!g_a) return 0;
    int ms = g_a->aheadMs() + g_a->used * 250 / g_a->rate;
    return ms > 100 ? 100 : ms;
}

void npsx_audio_stats(int* underruns, int* dropped)
{
    *underruns = g_a ? g_a->underruns : 0;
    *dropped = g_a ? g_a->dropped : 0;
}

}
