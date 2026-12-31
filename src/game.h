// Layar game: host libretro tanpa Qt. Tahap 2: gambar + tombol fisik (belum ada suara).
#include <stdint.h>
#include <string.h>
#include <stdio.h>
#include "libretro.h"

static TUint32* gOut; static TInt gStride, gW, gH; static TInt gSkip = 2; static TBool gChanged; static TBool gFlip; static TUint32 gPad; static TBool gXrgb;
static bool EnvCb(unsigned cmd, void* data)
    {
    switch (cmd)
        {
        case RETRO_ENVIRONMENT_SET_PIXEL_FORMAT: gXrgb = *(int*)data == RETRO_PIXEL_FORMAT_XRGB8888; return true;
        case RETRO_ENVIRONMENT_GET_SYSTEM_DIRECTORY: *(const char**)data = "E:\\PS1\\bios"; return true;
        case RETRO_ENVIRONMENT_GET_SAVE_DIRECTORY: *(const char**)data = "E:\\PS1\\saves"; return true;
        case RETRO_ENVIRONMENT_GET_VARIABLE_UPDATE: *(bool*)data = gChanged; gChanged = EFalse; return true;
        case RETRO_ENVIRONMENT_GET_VARIABLE:
            {
            retro_variable* v = (retro_variable*)data;
            v->value = NULL;
            if (!strcmp(v->key, "pcsx_rearmed_drc")) v->value = "disabled";
            else if (!strcmp(v->key, "pcsx_rearmed_frameskip_type")) v->value = "fixed_interval";
            else if (!strcmp(v->key, "pcsx_rearmed_frameskip_interval")) { static const char* const n[] = { "0", "1", "2", "3", "4" }; v->value = n[gSkip]; }
            return v->value != NULL;
            }
        default: return false;
        }
    }
static void VideoCb(const void* d, unsigned w, unsigned h, size_t pitch)
    {
    if (!d || !gOut || !w || !h) return;
    TInt dw = gW, dh = gW * 3 / 4;              // pas 4:3 di layar
    if (dh > gH) { dh = gH; dw = gH * 4 / 3; }
    TInt ox = (gW - dw) / 2, oy = (gH - dh) / 2, du = (w << 16) / dw;
    for (TInt y = 0; y < dh; y++)
        {
        const TUint8* row = (const TUint8*)d + (y * h / dh) * pitch;
        TInt step = gFlip ? -1 : 1;
        TUint32* p = gOut + (gFlip ? (gH - 1 - oy - y) * gStride + gW - 1 - ox : (oy + y) * gStride + ox);
        TUint32 u = 0;
        for (TInt x = 0; x < dw; x++, p += step, u += du)
            {
            if (gXrgb) { *p = ((const TUint32*)row)[u >> 16]; continue; }
            TUint32 c = ((const TUint16*)row)[u >> 16];
            *p = ((c & 0xF800) << 8) | ((c & 0x07E0) << 5) | ((c & 0x001F) << 3);
            }
        }
    }
static void AudioCb(int16_t, int16_t) {}
static size_t AudioBatchCb(const int16_t*, size_t n) { return n; }
static void PollCb() {}
static int16_t InputCb(unsigned port, unsigned dev, unsigned, unsigned id)
    { return (!port && dev == RETRO_DEVICE_JOYPAD && id < 16) ? (gPad >> id) & 1 : 0; }

class CGame : public CCoeControl
    {
public:
    TBool ConstructL(const TRect& aRect, const TDesC& aPath, TBool aFlip, TCallBack aDone)
        {
        iDoneCb = aDone; gFlip = aFlip; gPad = 0; gXrgb = EFalse;
        CreateWindowL(); SetRect(aRect);
        iBmp = new (ELeave) CFbsBitmap;
        User::LeaveIfError(iBmp->Create(Size(), EColor16MU));
        gW = Size().iWidth; gH = Size().iHeight;
        gStride = CFbsBitmap::ScanLineLength(gW, EColor16MU) / 4;
        iBmp->LockHeap(); memset(iBmp->DataAddress(), 0, gStride * gH * 4); iBmp->UnlockHeap();
        TBuf8<KMaxFileName + 1> path;
        for (TInt i = 0; i < aPath.Length(); i++) path.Append(aPath[i]);   // nama ASCII
        retro_set_environment(EnvCb); retro_set_video_refresh(VideoCb);
        retro_set_audio_sample(AudioCb); retro_set_audio_sample_batch(AudioBatchCb);
        retro_set_input_poll(PollCb); retro_set_input_state(InputCb);
        retro_init(); iInit = ETrue;
        iName.Copy(TParsePtrC(aPath).Name().Left(80));
        retro_game_info gi = { (const char*)path.PtrZ(), NULL, 0, NULL };
        if (!retro_load_game(&gi)) return EFalse;   // tanpa leave
        iLoaded = ETrue;
        ActivateL();
        iIdle = CIdle::NewL(CActive::EPriorityIdle);
        iIdle->Start(TCallBack(Step, this));
        return ETrue;
        }
    ~CGame()
        {
        delete iIdle;
        if (iLoaded) retro_unload_game();
        if (iInit) retro_deinit();
        gOut = NULL; delete iBmp;
        }
    TKeyResponse OfferKeyEventL(const TKeyEvent& aKey, TEventCode aType)
        {
        TInt s = aKey.iScanCode;
        TBool menuKey = s == EStdKeyBackspace || s == EStdKeyDevice0 || s == EStdKeyDevice1;
        if (iMenu)
            {
            if (aType == EEventKeyDown)
                {
                iNote = KNullDesC;
                if (s == EStdKeyUpArrow) iSel = (iSel + 4) % 5;
                else if (s == EStdKeyDownArrow) iSel = (iSel + 1) % 5;
                else if (menuKey) Resume();
                else if (s == EStdKeyDevice3 || s == EStdKeyEnter) iArmed = ETrue;
                DrawNow();
                }
            // aksi saat tombol dilepas, supaya tidak tembus ke layar library
            else if (aType == EEventKeyUp && iArmed && (s == EStdKeyDevice3 || s == EStdKeyEnter))
                {
                iArmed = EFalse;
                if (iSel == 0) Resume();
                else if (iSel == 1) iNote.Copy(State(ETrue) ? _L("State disimpan") : _L("Gagal menyimpan"));
                else if (iSel == 2) iNote.Copy(State(EFalse) ? _L("State dimuat") : _L("Gagal memuat"));
                else if (iSel == 3) { gSkip = (gSkip + 1) % 5; gChanged = ETrue; }
                else { iQuit = ETrue; Resume(); }
                DrawNow();
                }
            return EKeyWasConsumed;
            }
        if (menuKey)
            {
            if (aType == EEventKeyDown) { Log(_L8("menu: buka")); iMenu = ETrue; iSel = 0; gPad = 0; DrawNow(); Log(_L8("menu: tampil")); }
            return EKeyWasConsumed;
            }
        static const TInt map[][2] = {
            {EStdKeyUpArrow,4},{EStdKeyDownArrow,5},{EStdKeyLeftArrow,6},{EStdKeyRightArrow,7},
            {EStdKeyDevice3,0},{EStdKeyEnter,0},{'L',0},{'Z',0},{'8',0},{'P',8},{'X',8},{'9',8},
            {'K',1},{'A',1},{'7',1},{'O',9},{'S',9},{'5',9},{'U',10},{'Q',10},{'4',10},
            {'J',12},{'1',12},{'I',11},{'W',11},{'6',11},{'M',13},{'2',13},{'3',13},
            {EStdKeySpace,3},{'0',3},{EStdKeyLeftShift,2},{EStdKeyRightShift,2},{EStdKeyHash,2}};
        for (TUint i = 0; i < sizeof(map) / sizeof(map[0]); i++)
            if (map[i][0] == s)
                {
                TInt id = map[i][1];
                if (gFlip && id >= 4 && id <= 7) id ^= 1;   // layar terbalik: arah ikut dibalik
                if (aType == EEventKeyDown) gPad |= 1 << id;
                else if (aType == EEventKeyUp) gPad &= ~(1 << id);
                return EKeyWasConsumed;
                }
        return EKeyWasConsumed;
        }
private:
    void Resume()
        {
        iMenu = EFalse;
        if (!iIdle->IsActive()) iIdle->Start(TCallBack(Step, this));
        }
    TBool State(TBool aSave)
        {
        iCoeEnv->FsSession().MkDirAll(_L("E:\\PS1\\saves\\"));
        TBuf8<128> path(_L8("E:\\PS1\\saves\\"));
        for (TInt i = 0; i < iName.Length(); i++) path.Append(iName[i]);
        path.Append(_L8(".st1"));
        size_t n = retro_serialize_size();
        void* buf = User::Alloc(n);
        FILE* f = buf ? fopen((const char*)path.PtrZ(), aSave ? "wb" : "rb") : NULL;
        TBool ok = EFalse;
        if (f)
            {
            if (aSave) ok = retro_serialize(buf, n) && fwrite(buf, 1, n, f) == n;
            else { size_t got = fread(buf, 1, n, f); ok = got && retro_unserialize(buf, got); }
            fclose(f);
            }
        User::Free(buf);
        return ok;
        }
    static TInt Step(TAny* aSelf)
        {
        CGame* g = static_cast<CGame*>(aSelf);
        if (g->iQuit) { TCallBack cb = g->iDoneCb; cb.CallBack(); return 0; }
        if (g->iMenu) return 0;   // objek ini dihapus
        g->iBmp->LockHeap(); gOut = g->iBmp->DataAddress();
        retro_run();
        g->iBmp->UnlockHeap();
        User::ResetInactivityTime();
        g->DrawNow();
        g->iCoeEnv->WsSession().Flush();
        return 1;
        }
    void Draw(const TRect&) const
        {
        CWindowGc& gc = SystemGc();
        gc.BitBlt(TPoint(0, 0), iBmp);
        if (!iMenu) return;
        TInt w = 220, h = 5 * 28 + 44;
        TPoint o((Size().iWidth - w) / 2, (Size().iHeight - h) / 2);
        gc.SetBrushStyle(CGraphicsContext::ESolidBrush);
        gc.SetBrushColor(TRgb(20, 30, 45));
        gc.SetPenColor(TRgb(180, 200, 220));
        gc.DrawRect(TRect(o, TSize(w, h)));
        gc.UseFont(iCoeEnv->NormalFont());
        TBuf<24> skip; skip.Format(_L("Frameskip: %d"), gSkip);
        for (TInt i = 0; i < 5; i++)
            {
            TPtrC t(i == 0 ? _L("Lanjutkan") : i == 1 ? _L("Simpan state") : i == 2 ? _L("Muat state") : _L("Keluar"));
            if (i == 3) t.Set(skip);
            gc.SetBrushColor(i == iSel ? TRgb(60, 100, 140) : TRgb(20, 30, 45));
            gc.SetPenColor(KRgbWhite);
            gc.DrawText(t, TRect(TPoint(o.iX + 8, o.iY + 8 + i * 28), TSize(w - 16, 26)), 20, CGraphicsContext::ECenter);
            }
        gc.SetBrushColor(TRgb(20, 30, 45));
        gc.DrawText(iNote, TRect(TPoint(o.iX + 8, o.iY + 152), TSize(w - 16, 26)), 20, CGraphicsContext::ECenter);
        gc.DiscardFont();
        }
    CFbsBitmap* iBmp; CIdle* iIdle; TCallBack iDoneCb; TBool iQuit, iInit, iLoaded, iMenu, iArmed; TInt iSel;
    TBuf<80> iName; TBuf<24> iNote;
    };
