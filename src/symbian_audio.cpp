// Output audio asli Symbian (CMdaAudioOutputStream): volume perangkat bisa dipasang maksimum,
// dan data dikirim per blok tetap dengan pengisian awal supaya tidak kresek saat buffer kosong.
#include <e32std.h>
#include <string.h>
#include <MdaAudioOutputStream.h>
#include <mda/common/audio.h>
#include "wsola.h"

namespace {

int g_stretch = 1;           // Menu > Audio > Time-stretch (1 = ON: nada tetap, 0 = OFF: resampler)

const int KRing   = 32768;   // antrean PCM
const int KBlock  = 4096;    // ~23 ms stereo 44,1 kHz
const int KSlots  = 4;       // blok yang sedang disalin perangkat
const int KAheadMs = 140;    // batas audio yang sudah diserahkan tapi belum terdengar
const int KPrime  = 3;       // blok minimum sebelum mulai / mulai lagi
const int KTargetMs = 100;   // isi antrean yang dijaga oleh rate control
const int KMaxStretch = 25;  // batas peregangan/pemampatan, persen (pitch turun/naik paling banyak segini)

class NpsxAudio : public MMdaAudioOutputStreamCallback
{
public:
    CMdaAudioOutputStream* stream;
    TMdaAudioDataSettings settings;
    HBufC8* slot[KSlots];
    bool busy[KSlots];
    unsigned ring32[KRing / 4];   // unsigned agar rata 4 byte (akses short aman di ARM)
    unsigned char* ring() { return (unsigned char*)ring32; }
    int head, used, rate, underruns, dropped;
    bool ready, priming, closing;
    TUint32 playEnd;   // perkiraan waktu (ms) saat semua audio yang diserahkan selesai diputar
    // Dynamic rate control: resampler linear yang rasionya mengikuti isi antrean, sehingga kecepatan
    // audio mengikuti kecepatan emulasi sebenarnya (bukan 60 FPS tetap). Tidak ada celah = tidak kresek.
    int prevL, prevR;     // frame input sebelumnya (untuk interpolasi)
    unsigned pos;         // posisi pecahan 16.16 di antara prev dan frame input berikutnya
    int fillSm;           // isi antrean (ms) yang sudah dihaluskan
    unsigned step;        // 16.16: berapa frame input per 1 frame output (65536 = kecepatan normal)
    bool stretch;         // true: WSOLA (nada tetap); false: resampler linear (nada ikut berubah)
    Wsola ws;
    short wsOut[Wsola::Hs * 2];

    NpsxAudio() : stream(0), head(0), used(0), rate(44100), underruns(0), dropped(0),
                  ready(false), priming(true), closing(false), playEnd(0),
                  prevL(0), prevR(0), pos(0), fillSm(KTargetMs), step(65536), stretch(g_stretch != 0)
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
            memcpy(out, ring() + head, first);
            memcpy(out + first, ring(), KBlock - first);
            head = (head + KBlock) % KRing;
            used -= KBlock;
            busy[i] = true;
            playEnd = nowMs() + aheadMs() + blockMs();
            stream->WriteL(*slot[i]);
        }
    }

    int fillMs() const { return aheadMs() + used * 250 / rate; }

    void push(const void* data, int bytes)
    {
        const short* in = (const short*)data;
        const int frames = bytes / 4;

        // P-controller pada isi antrean: antrean menipis -> output diregangkan (step < 1), menggemuk -> dimampatkan.
        fillSm += (fillMs() - fillSm) / 4;
        int err = fillSm - KTargetMs;                         // ms
        int dev = err * 131;                                  // 0,2% per ms, dalam satuan 1/65536
        const int lim = 65536 * KMaxStretch / 100;
        if (dev > lim) dev = lim; else if (dev < -lim) dev = -lim;
        step = (unsigned)(65536 + dev);

        if (stretch) {
            if (ws.feed(in, frames)) dropped++;
            while (KRing - used >= Wsola::Hs * 4 && ws.pull(step, wsOut)) {
                const int n = Wsola::Hs * 4;
                int tail = (head + used) % KRing;
                int first = KRing - tail; if (first > n) first = n;
                memcpy(ring() + tail, wsOut, first);
                memcpy(ring(), (const unsigned char*)wsOut + first, n - first);
                used += n;
            }
            pump();
            return;
        }

        for (int f = 0; f < frames; f++) {
            const int curL = in[f * 2], curR = in[f * 2 + 1];
            while (pos < 65536) {
                if (KRing - used < 4) { dropped++; pos = 65536; break; }
                const int oL = prevL + (int)(((long long)(curL - prevL) * (int)pos) >> 16);
                const int oR = prevR + (int)(((long long)(curR - prevR) * (int)pos) >> 16);
                int tail = (head + used) % KRing;
                short* d = (short*)(ring() + tail);              // tail selalu kelipatan 4, tidak melewati batas ring
                d[0] = (short)oL; d[1] = (short)oR;
                used += 4;
                pos += step;
            }
            pos -= 65536;
            prevL = curL; prevR = curR;
        }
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

// Menu > Audio > Time-stretch. Boleh dipanggil kapan saja (sebelum/sesudah audio dibuka).
void npsx_audio_set_stretch(int on)
{
    g_stretch = on ? 1 : 0;
    if (g_a && g_a->stretch != (g_stretch != 0)) {
        g_a->stretch = (g_stretch != 0);
        g_a->ws.reset(); g_a->pos = 0; g_a->prevL = g_a->prevR = 0;
    }
}

void npsx_audio_write(const void* data, int bytes) { if (g_a) g_a->push(data, bytes); }

// isi antrean 0..100 (100 = 100 ms atau lebih, termasuk yang sudah di perangkat), untuk auto-frameskip
int npsx_audio_fill()
{
    if (!g_a) return 0;
    int ms = g_a->fillMs();
    if (g_a->step < 65536 - 65536 * 2 / 100 && ms > 25) ms = 25;   // emulasi lambat -> minta frameskip
    return ms > 100 ? 100 : ms;
}

void npsx_audio_stats(int* underruns, int* dropped)
{
    *underruns = g_a ? g_a->underruns : 0;
    *dropped = g_a ? g_a->dropped : 0;
}

}
