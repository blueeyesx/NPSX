#include <hal.h>
// Layar game: host libretro tanpa Qt. Tahap 2: gambar + tombol fisik (belum ada suara).
#include <stdint.h>
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include "libretro.h"

extern "C" void npsx_trace(const char* aMsg)   // dipanggil dari core
    { Log(TPtrC8((const TUint8*)aMsg)); }

static TUint32* gOut; static TInt gStride, gW, gH; static TInt gSkip = 2; static TBool gChanged; static TBool gFlip; static TBool gFull; static TUint32 gPad; static TBool gXrgb; static TBool gDrc; static TBool gReverb; static TBool gInterp;
// orientasi: 0 Auto, 1 Potret, 2 Landscape, 3 Landscape terbalik, 4 Potret terbalik
static TInt gOrient = 0; static TBool gOrientKey = ETrue; static TInt gClock = 0;
static TBool gAutoSkip = ETrue, gFps = ETrue; static TInt gDrawn;
static TInt gUser[16];   // tombol pengganti per id libretro, 0 = bawaan
static const TInt KBtn[14] = { 4,5,6,7, 0,8,1,9, 10,12,11,13, 2,3 };
static const char* const KBtnName[14] = { "Atas","Bawah","Kiri","Kanan","X","O","Kotak","Segitiga","L1","L2","R1","R2","Select","Start" };
// teks tombol bawaan (urutan sama dengan KBtnName): keypad (N95) dan QWERTY (E72)
static const char* const KDefPad[14] = { "Atas","Bawah","Kiri","Kanan","Tengah","4","5","1","7","0","9","8","Call","SK Kiri" };
static const char* const KDefQw[14] = { "Atas/T","Bawah/B","Kiri/F","Kanan/H","Tengah","Q/P","A/I","W/O","S/K","Z/,","D/L","X/.","E/Enter","Spasi" };
static TBool IsQwerty()
    {
    if (gUser[15]) return gUser[15] == 2;   // dipilih pengguna
    TInt k = 0;
    return HAL::Get(HALData::EKeyboard, k) == KErrNone && (k & HALData::EKeyboard_Full) && !(k & HALData::EKeyboard_Keypad);
    }
static void KeyFile(TBool aSave)
    {
    RFs& fs = CEikonEnv::Static()->FsSession(); RFile f;
    TPtr8 p(reinterpret_cast<TUint8*>(gUser), sizeof(gUser), sizeof(gUser));
    _LIT(K, "E:\\PS1\\keys.cfg");
    if (aSave) { fs.MkDirAll(K); if (f.Replace(fs, K, EFileWrite) == KErrNone) { f.Write(p); f.Close(); } }
    else if (f.Open(fs, K, EFileRead) == KErrNone)
        { if (f.Read(p) != KErrNone || p.Length() != sizeof(gUser)) Mem::FillZ(gUser, sizeof(gUser)); f.Close(); }
    }
static void ApplyOrient()
    {
    gFlip = gOrient >= 3;
    CAknAppUi* ui = static_cast<CAknAppUi*>(CEikonEnv::Static()->EikAppUi());
    TRAP_IGNORE(ui->SetOrientationL(
        (gOrient == 1 || gOrient == 4) ? CAknAppUiBase::EAppUiOrientationPortrait :
        (gOrient == 2 || gOrient == 3) ? CAknAppUiBase::EAppUiOrientationLandscape :
                                         CAknAppUiBase::EAppUiOrientationUnspecified));
    }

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
            if (!strcmp(v->key, "pcsx_rearmed_drc")) v->value = gDrc ? "enabled" : "disabled";
            else if (!strcmp(v->key, "pcsx_rearmed_frameskip_type")) v->value = "fixed_interval";
            else if (!strcmp(v->key, "pcsx_rearmed_frameskip_interval")) { static const char* const n[] = { "0", "1", "2", "3", "4" }; v->value = n[gSkip]; }
            if (!strcmp(v->key, "pcsx_rearmed_psxclock"))
                { static const char* const c[] = { "auto", "30", "40", "50", "70" }; v->value = c[gClock]; }
            if (!strcmp(v->key, "pcsx_rearmed_spu_reverb")) v->value = gReverb ? "enabled" : "disabled";
            if (!strcmp(v->key, "pcsx_rearmed_spu_interpolation")) v->value = gInterp ? "simple" : "off";
            return v->value != NULL;
            }
        default: return false;
        }
    }
static void VideoCb(const void* d, unsigned w, unsigned h, size_t pitch)
    {
    if (!d || !gOut || !w || !h) return;
    gDrawn++;
    TInt dw = gW, dh = gW * 3 / 4;              // pas 4:3 di layar
    if (dh > gH) { dh = gH; dw = gH * 4 / 3; }
    if (gFull) { dw = gW; dh = gH; }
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
extern "C" {
int npsx_audio_open(int rate); void npsx_audio_close();
void npsx_audio_write(const void* data, int bytes); void npsx_audio_set_stretch(int on);
}
static TInt gVol = 10; static TBool gStretch = ETrue; static TInt gGain = 256;   // gain 8.8
static void AudioCb(int16_t, int16_t) {}
// volume + limiter sama seperti NPSX E6: puncak tidak pernah dipotong
static size_t AudioBatchCb(const int16_t* d, size_t frames)
    {
    static int16_t out[2048];
    for (size_t done = 0; done < frames; )
        {
        TInt part = Min(TInt(frames - done), 1024), samples = part * 2, peak = 1;
        const int16_t* in = d + done * 2;
        for (TInt i = 0; i < samples; i++) peak = Max(peak, Abs(TInt(in[i])));
        TInt target = Min((32500 * 256) / peak, gVol * 256 / 100);
        gGain = target < gGain ? target : gGain + (target - gGain + 15) / 16;
        for (TInt i = 0; i < samples; i++) out[i] = int16_t((in[i] * gGain) >> 8);
        npsx_audio_write(out, samples * 2);
        done += part;
        }
    return frames;
    }
static void PollCb() {}
static int16_t InputCb(unsigned port, unsigned dev, unsigned, unsigned id)
    { return (!port && dev == RETRO_DEVICE_JOYPAD && id < 16) ? (gPad >> id) & 1 : 0; }

class CGame : public CCoeControl
    {
public:
    TBool ConstructL(const TRect& aRect, const TDesC& aPath, TBool aFlip, TCallBack aDone)
        {
        Log(_L8("game: mulai")); iFrames = 0;
        KeyFile(EFalse); iShownFps = 0; iCount = 0; gDrawn = 0; iFpsW = 0; iStatMs = User::NTickCount();
        iDoneCb = aDone; gFlip = aFlip; gPad = 0; gXrgb = EFalse;
        CreateWindowL(); Log(_L8("game: window ok")); SetRect(aRect); Log(_L8("game: rect ok"));
        iBmp = new (ELeave) CFbsBitmap;
        User::LeaveIfError(iBmp->Create(Size(), EColor16MU));
        Log(_L8("game: bitmap ok"));
        gW = Size().iWidth; gH = Size().iHeight;
        gStride = CFbsBitmap::ScanLineLength(gW, EColor16MU) / 4;
        iBmp->LockHeap(); Mem::FillZ(iBmp->DataAddress(), gStride * gH * 4); iBmp->UnlockHeap();
        Log(_L8("game: bersih ok"));
        iSlot = 1;
        iMenuBmp = new (ELeave) CFbsBitmap;
        User::LeaveIfError(iMenuBmp->Create(Size(), EColor16MU));
        Log(_L8("game: bitmap menu ok"));
        iMenuDev = CFbsBitmapDevice::NewL(iMenuBmp);
        Log(_L8("game: device ok"));
        User::LeaveIfError(iMenuDev->CreateContext(iMenuGc));
        Log(_L8("game: context ok"));
        TFontSpec spec(_L("Nokia Sans S60"), 14);
        spec.iFontStyle.SetStrokeWeight(EStrokeWeightBold);
        User::LeaveIfError(iCoeEnv->ScreenDevice()->GetNearestFontInPixels(iFont, spec));
        TFontSpec small(_L("Nokia Sans S60"), 12);
        User::LeaveIfError(iCoeEnv->ScreenDevice()->GetNearestFontInPixels(iTiny, small));
        Log(_L8("game: layar siap"));
        TBuf8<KMaxFileName + 1> path;
        for (TInt i = 0; i < aPath.Length(); i++) path.Append(aPath[i]);   // nama ASCII
        retro_set_environment(EnvCb); retro_set_video_refresh(VideoCb);
        retro_set_audio_sample(AudioCb); retro_set_audio_sample_batch(AudioBatchCb);
        retro_set_input_poll(PollCb); retro_set_input_state(InputCb);
        Log(_L8("game: retro_init"));
        retro_init(); iInit = ETrue;
        Log(_L8("game: init ok"));
        TInt slash = aPath.LocateReverse('\\');
        TPtrC nm(aPath.Mid(slash + 1));
        TInt dot = nm.LocateReverse('.');
        if (dot > 0) nm.Set(nm.Left(dot));
        iName.Copy(nm.Left(80));
        Log(_L8("game: load_game"));
        retro_game_info gi = { (const char*)path.PtrZ(), NULL, 0, NULL };
        if (!retro_load_game(&gi)) return EFalse;   // tanpa leave
        iLoaded = ETrue;
        Log(_L8("game: load ok"));
        retro_system_av_info av;
        retro_get_system_av_info(&av);
        iFrameUs = TInt(1000000.0 / (av.timing.fps > 1 ? av.timing.fps : 60.0));
        iDueUs = 0; iLastMs = User::NTickCount();
        npsx_audio_set_stretch(gStretch);
        Log(_L8("game: audio"));
        npsx_audio_open(TInt(av.timing.sample_rate));
        Log(_L8("game: audio ok"));
        ActivateL();
        iIdle = CIdle::NewL(CActive::EPriorityIdle);
        iIdle->Start(TCallBack(Step, this));
        return ETrue;
        }
    ~CGame()
        {
        delete iIdle;
        npsx_audio_close();
        if (iLoaded) retro_unload_game();
        if (iInit) retro_deinit();
        gOut = NULL; delete iBmp;
        delete iMenuGc; delete iMenuDev; delete iMenuBmp;
        if (iFont) iCoeEnv->ScreenDevice()->ReleaseFont(iFont);
        if (iTiny) iCoeEnv->ScreenDevice()->ReleaseFont(iTiny);
        }
    void SizeChanged()   // layar diputar: buat ulang buffer sesuai ukuran baru
        {
        if (!iFont || !iBmp || !iMenuBmp) return;   // belum selesai dibuat
        TSize s = Size();
        if (s.iWidth == gW && s.iHeight == gH) return;
        delete iMenuGc; iMenuGc = NULL; delete iMenuDev; iMenuDev = NULL;
        if (iBmp->Resize(s) != KErrNone || iMenuBmp->Resize(s) != KErrNone) { iQuit = ETrue; return; }
        TRAPD(err, iMenuDev = CFbsBitmapDevice::NewL(iMenuBmp));
        if (err != KErrNone || iMenuDev->CreateContext(iMenuGc) != KErrNone) { iQuit = ETrue; return; }
        gW = s.iWidth; gH = s.iHeight; iFpsW = 0;
        gStride = CFbsBitmap::ScanLineLength(gW, EColor16MU) / 4;
        iBmp->LockHeap(); Mem::FillZ(iBmp->DataAddress(), gStride * gH * 4); iBmp->UnlockHeap();
        if (iMenu) RenderMenu();
        }
    TKeyResponse OfferKeyEventL(const TKeyEvent& aKey, TEventCode aType)
        {
        TInt s = aKey.iScanCode;
        TBool menuKey = s == EStdKeyBackspace || s == EStdKeyDevice1;   // softkey kiri = Start
        if (iWait)   // menunggu tombol baru untuk mapping
            {
            if (aType == EEventKeyDown)
                {
                iWait = EFalse;
                if (!menuKey)
                    {
                    for (TInt k = 0; k < 14; k++) if (gUser[k] == s) gUser[k] = 0;
                    gUser[KBtn[iBtn]] = s; KeyFile(ETrue);
                    }
                iNote.Copy(menuKey ? _L("Dibatalkan") : _L("Tombol disimpan"));
                RenderMenu(); DrawNow();
                }
            return EKeyWasConsumed;
            }
        if (gOrientKey && (s == '*' || s == EStdKeyNkpAsterisk))
            {
            if (aType == EEventKeyDown)
                {
                SetOrient((gOrient + 1) % 5);
                if (iMenu) RenderMenu();
                DrawNow();
                }
            return EKeyWasConsumed;
            }
        if (iMenu)
            {
            if (gFlip)   // layar terbalik: arah ikut dibalik
                {
                if (s == EStdKeyUpArrow) s = EStdKeyDownArrow;
                else if (s == EStdKeyDownArrow) s = EStdKeyUpArrow;
                else if (s == EStdKeyLeftArrow) s = EStdKeyRightArrow;
                else if (s == EStdKeyRightArrow) s = EStdKeyLeftArrow;
                }
            TBool ok = s == EStdKeyDevice3 || s == EStdKeyEnter;
            // navigasi memakai EEventKey supaya berulang selama ditahan
            TBool arrow = s == EStdKeyUpArrow || s == EStdKeyDownArrow || s == EStdKeyLeftArrow || s == EStdKeyRightArrow;
            if (arrow ? aType == EEventKey : aType == EEventKeyDown)
                {
                iNote.Zero();
                TInt n = Count();
                if (s == EStdKeyUpArrow) iSel = (iSel + n - 1) % n;
                else if (s == EStdKeyDownArrow) iSel = (iSel + 1) % n;
                else if (iPage == 3 && (s == EStdKeyLeftArrow || s == EStdKeyRightArrow)) { if (iSel == 0) Change(1); else iSel = (iSel + 7) % 16 + 1; }
                else if (s == EStdKeyLeftArrow) Change(-1);
                else if (s == EStdKeyRightArrow) Change(1);
                else if (menuKey) Back();
                else if (ok) iArmed = ETrue;
                }
            // aksi saat tombol dilepas, supaya tidak tembus ke layar library
            else if (aType == EEventKeyUp && iArmed && ok)
                {
                iArmed = EFalse;
                Activate();
                }
            else return EKeyWasConsumed;
            if (iMenu) RenderMenu();
            DrawNow();
            return EKeyWasConsumed;
            }
        if (menuKey)
            {
            if (aType == EEventKeyDown) { Log(_L8("menu: buka")); iMenu = ETrue; iPage = 0; iSel = 0; iArmed = EFalse; iNote.Zero(); gPad = 0; RenderMenu(); DrawNow(); Log(_L8("menu: tampil")); }
            return EKeyWasConsumed;
            }
        for (TInt u = 0; u < 14; u++)
            if (gUser[u] && gUser[u] == s)
                {
                TInt id = u;
                if (gFlip && id >= 4 && id <= 7) id ^= 1;
                if (aType == EEventKeyDown) gPad |= 1 << id;
                else if (aType == EEventKeyUp) gPad &= ~(1 << id);
                return EKeyWasConsumed;
                }
        // {kode tombol, id libretro}
        static const TInt pad[][2] = {
            {EStdKeyUpArrow,4},{EStdKeyDownArrow,5},{EStdKeyLeftArrow,6},{EStdKeyRightArrow,7},{EStdKeyDevice3,0},
            {'4',8},{'5',1},{'1',9},{'7',10},{'0',12},{'9',11},{'8',13},{EStdKeyDevice0,3},{EStdKeyYes,2}};
        static const TInt qw[][2] = {
            {EStdKeyUpArrow,4},{'T',4},{'2',4},{EStdKeyDownArrow,5},{'B',5},{'8',5},
            {EStdKeyLeftArrow,6},{'F',6},{'4',6},{EStdKeyRightArrow,7},{'H',7},{'6',7},{EStdKeyDevice3,0},
            {'Q',8},{'P',8},{'A',1},{'I',1},{'W',9},{'O',9},{'S',10},{'K',10},
            {'Z',12},{EStdKeyComma,12},{',',12},{'D',11},{'L',11},{'X',13},{EStdKeyFullStop,13},{'.',13},
            {EStdKeyDevice0,3},{EStdKeySpace,3},{EStdKeyYes,2},{'E',2},{EStdKeyEnter,2}};
        const TBool q = IsQwerty();
        const TInt (*map)[2] = q ? qw : pad;
        const TUint count = q ? sizeof(qw) / sizeof(qw[0]) : sizeof(pad) / sizeof(pad[0]);
        for (TUint i = 0; i < count; i++)
            if (map[i][0] == s && !gUser[map[i][1]])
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
    enum { EResume, ESave, ELoad, ESlot, EVideo, EAudio, EExit, ESkip, EAspect, EDrc, EClock, EOrient, EOrientKey, EVolPreset, EVol, EStretch, EBack, EMap, EMapSel, EMapSet, EMapReset, EAutoSkip, EFpsShow, EReverb, EInterp, EModel };
    TInt Count() const { return iPage == 0 ? 8 : iPage == 1 ? 9 : iPage == 2 ? 6 : 17; }
    TInt IdAt(TInt i) const
        {
        static const TInt p0[] = { EResume, ESave, ELoad, ESlot, EVideo, EAudio, EMap, EExit };
        static const TInt p1[] = { ESkip, EAutoSkip, EFpsShow, EAspect, EDrc, EClock, EOrient, EOrientKey, EBack };
        static const TInt p2[] = { EVolPreset, EVol, EStretch, EReverb, EInterp, EBack };
        if (iPage == 3) return i == 0 ? TInt(EModel) : i < 15 ? 99 + i : i == 15 ? TInt(EMapReset) : TInt(EBack);
        return iPage == 0 ? p0[i] : iPage == 1 ? p1[i] : p2[i];
        }
    TInt Id() const { return IdAt(iSel); }
    void Resume()
        {
        iMenu = EFalse; iFpsW = 0;
        iCount = 0; gDrawn = 0; iStatMs = User::NTickCount();
        iBmp->LockHeap(); Mem::FillZ(iBmp->DataAddress(), gStride * gH * 4); iBmp->UnlockHeap();
        if (!iIdle->IsActive()) iIdle->Start(TCallBack(Step, this));
        }
    void Back()
        {
        if (iPage) { iSel = iPage == 1 ? 4 : iPage == 2 ? 5 : 6; iPage = 0; }
        else Resume();
        }
    void SetOrient(TInt aNew)
        {
        TBool old = gFlip;
        gOrient = aNew; gPad = 0;
        if (old != (gOrient >= 3))   // gambar terakhir ikut diputar 180
            { iBmp->LockHeap(); Mirror(iBmp->DataAddress()); iBmp->UnlockHeap(); }
        ApplyOrient();
        }
    void Change(TInt aDir)
        {
        TInt id = Id();
        if (id == ESlot) iSlot = (iSlot - 1 + aDir + 5) % 5 + 1;
        else if (id == ESkip) { gSkip = (gSkip + aDir + 5) % 5; gChanged = ETrue; }
        else if (id == EAutoSkip) { gAutoSkip = !gAutoSkip; if (!gAutoSkip) gChanged = ETrue; }
        else if (id == EFpsShow) gFps = !gFps;
        else if (id == EModel) { gUser[15] = IsQwerty() ? 1 : 2; KeyFile(ETrue); }
        else if (id == EReverb) { gReverb = !gReverb; gChanged = ETrue; }
        else if (id == EInterp) { gInterp = !gInterp; gChanged = ETrue; }
        else if (id == EAspect) gFull = !gFull;
        else if (id == EDrc) { gDrc = !gDrc; gChanged = ETrue; Log(gDrc ? _L8("dynarec: ON") : _L8("dynarec: OFF")); }
        else if (id == EClock) { gClock = (gClock + aDir + 5) % 5; gChanged = ETrue; }
        else if (id == EOrient) SetOrient((gOrient + aDir + 5) % 5);
        else if (id == EOrientKey) gOrientKey = !gOrientKey;
        else if (id == EStretch) { gStretch = !gStretch; npsx_audio_set_stretch(gStretch); }
        else if (id == EVolPreset)   // Kecil 10% - Sedang 25% - Tinggi 50%
            {
            if (aDir > 0) gVol = gVol < 10 ? 10 : gVol < 25 ? 25 : gVol < 50 ? 50 : 10;
            else gVol = gVol > 50 ? 50 : gVol > 25 ? 25 : gVol > 10 ? 10 : 50;
            }
        else if (id == EVol)
            {
            if (aDir > 0) gVol = gVol >= 400 ? 0 : gVol < 10 ? gVol + 1 : (gVol / 5 + 1) * 5;
            else gVol = gVol <= 0 ? 400 : gVol <= 10 ? gVol - 1 : ((gVol + 4) / 5 - 1) * 5;
            }
        }
    void Activate()
        {
        if (Id() >= 100) { iBtn = Id() - 100; iWait = ETrue; iNote.Copy(_L("Tekan tombol baru...")); return; }
        switch (Id())
            {
            case EResume: Resume(); break;
            case ESave: iNote.Copy(State(ETrue) ? _L("State disimpan") : _L("Gagal menyimpan")); break;
            case ELoad: iNote.Copy(State(EFalse) ? _L("State dimuat") : _L("Gagal memuat")); break;
            case EVideo: iPage = 1; iSel = 0; break;
            case EAudio: iPage = 2; iSel = 0; break;
            case EExit: iQuit = ETrue; Resume(); break;
            case EBack: Back(); break;
            case EMap: iPage = 3; iSel = 0; break;
            case EMapReset: Mem::FillZ(gUser, 14 * sizeof(TInt)); KeyFile(ETrue); iNote.Copy(_L("Tombol bawaan")); break;
            default: Change(1); break;
            }
        }
    TBool HasState() const
        {
        TFileName p(_L("E:\\PS1\\saves\\"));
        p.Append(iName); p.AppendFormat(_L(".st%d"), iSlot);
        TUint att;
        return iCoeEnv->FsSession().Att(p, att) == KErrNone;
        }
    void Label(TInt aId, TDes& aText) const
        {
        if (aId >= 100)
            {
            TInt b = aId - 100, k = gUser[KBtn[b]];
            TBuf<12> n, d; n.Copy(TPtrC8((const TUint8*)KBtnName[b])); d.Copy(TPtrC8((const TUint8*)(IsQwerty() ? KDefQw[b] : KDefPad[b])));
            aText.Format(_L("%S: "), &n);
            if (!k) aText.Append(d);
            else if (k > 32 && k < 127) aText.Append(TChar(k));
            else aText.AppendFormat(_L("kode %d"), k);
            return;
            }
        switch (aId)
            {
            case EResume: aText.Copy(_L("Lanjutkan game")); break;
            case ESave: aText.Format(_L("Simpan state (slot %d)"), iSlot); break;
            case ELoad: aText.Format(_L("Muat state (slot %d)"), iSlot);
                        if (!HasState()) aText.Append(_L(" - kosong"));
                        break;
            case ESlot: aText.Format(_L("Slot state: %d"), iSlot); break;
            case EVideo: aText.Copy(_L("Video  >")); break;
            case EAudio: aText.Copy(_L("Audio  >")); break;
            case EVolPreset: aText.Copy(_L("Tingkat suara: "));
                aText.Append(gVol == 0 ? _L("Mati") : gVol == 10 ? _L("Kecil") : gVol == 25 ? _L("Sedang") :
                             gVol == 50 ? _L("Tinggi") : _L("Manual"));
                break;
            case EVol: aText.Format(_L("Volume: %d%%"), gVol); break;
            case EStretch: aText.Copy(gStretch ? _L("Time-stretch: ON") : _L("Time-stretch: OFF")); break;
            case EExit: aText.Copy(_L("Keluar ke daftar game")); break;
            case ESkip: if (gSkip) aText.Format(_L("Frameskip: %d"), gSkip);
                        else aText.Copy(_L("Frameskip: Mati"));
                        break;
            case EDrc: aText.Copy(gDrc ? _L("Dynarec: ON") : _L("Dynarec: OFF")); break;
            case EClock: { static const TInt c[] = { 0, 30, 40, 50, 70 };
                if (gClock) aText.Format(_L("CPU Clock PSX: %d%%"), c[gClock]);
                else aText.Copy(_L("CPU Clock PSX: Auto")); } break;
            case EOrient: aText.Copy(_L("Orientasi: "));
                aText.Append(gOrient == 0 ? _L("Auto") : gOrient == 1 ? _L("Potrait") : gOrient == 2 ? _L("Landscape") :
                             gOrient == 3 ? _L("Landscape terbalik") : _L("Potrait terbalik"));
                break;
            case EOrientKey: aText.Copy(gOrientKey ? _L("Tombol Orientasi *: ON") : _L("Tombol Orientasi *: OFF")); break;
            case EMap: aText.Copy(_L("Mapping Tombol  >")); break;
            case EModel: aText.Copy(IsQwerty() ? _L("Model: E72 (Qwerty)") : _L("Model: N95 (Keypad)")); break;
            case EMapReset: aText.Copy(_L("Kembalikan default")); break;
            case EAutoSkip: aText.Copy(gAutoSkip ? _L("Frameskip Auto: ON") : _L("Frameskip Auto: OFF")); break;
            case EReverb: aText.Copy(gReverb ? _L("Reverb: ON") : _L("Reverb: OFF")); break;
            case EInterp: aText.Copy(gInterp ? _L("Interpolasi suara: ON") : _L("Interpolasi suara: OFF")); break;
            case EFpsShow: aText.Copy(gFps ? _L("Tampilkan FPS: ON") : _L("Tampilkan FPS: OFF")); break;
            case EAspect: aText.Copy(gFull ? _L("Aspect Ratio: Layar penuh") : _L("Aspect Ratio: 4:3")); break;
            default: aText.Copy(_L("<  Kembali")); break;
            }
        }
    void Mirror(TUint32* aBits)   // putar 180 derajat di tempat
        {
        for (TInt i = 0, j = gStride * gH - 1; i < j; i++, j--)
            { TUint32 t = aBits[i]; aBits[i] = aBits[j]; aBits[j] = t; }
        }
    // ---- gaya NGBA: kotak membulat anti-alias + skala mengikuti sisi pendek layar ----
    TInt SC(TInt v) const { return Max(1, v * Min(gW, gH) / 480); }
    static TUint32 Blend(TUint32 d, TUint32 s, TInt a)   // a = 0..256
        {
        return ((((s & 0xff00ff) * a + (d & 0xff00ff) * (256 - a)) >> 8) & 0xff00ff) |
               ((((s & 0x00ff00) * a + (d & 0x00ff00) * (256 - a)) >> 8) & 0x00ff00);
        }
    // aBits harus sudah dikunci. Hitungan pecahan hanya di keempat sudut.
    void Box(TUint32* aBits, const TRect& aR, TInt aRad, TUint32 aFill, TInt aFillA, TUint32 aEdge, TInt aEdgeA)
        {
        for (TInt y = Max(0, aR.iTl.iY); y < Min(gH, aR.iBr.iY); y++)
            {
            TInt ey = Min(y - aR.iTl.iY, aR.iBr.iY - 1 - y);
            for (TInt x = Max(0, aR.iTl.iX); x < Min(gW, aR.iBr.iX); x++)
                {
                TInt ex = Min(x - aR.iTl.iX, aR.iBr.iX - 1 - x);
                TInt cov = 256; TBool edge = ex == 0 || ey == 0;
                if (ex < aRad && ey < aRad)
                    {
                    TReal dx = aRad - ex - 0.5, dy = aRad - ey - 0.5, len;
                    Math::Sqrt(len, dx * dx + dy * dy);
                    TReal c = aRad - len + 0.5;
                    if (c <= 0) continue;
                    if (c < 1) cov = TInt(c * 256);
                    edge = len > aRad - 1;
                    }
                TUint32& p = aBits[y * gStride + x];
                p = edge && aEdgeA ? Blend(p, aEdge, aEdgeA * cov >> 8) : Blend(p, aFill, aFillA * cov >> 8);
                }
            }
        }
    TRect ItemRect(TInt i, TInt x, TInt y0, TInt pw, TInt colW, TInt rowh) const
        {
        if (iPage != 3 || i == 0)
            return TRect(x + 4, y0 + i * rowh, x + pw - 4, y0 + i * rowh + rowh - 3);
        TInt cx = x + 4 + ((i - 1) / 8) * colW, cy = y0 + ((i - 1) % 8 + 1) * rowh;
        return TRect(cx, cy, cx + colW - 3, cy + rowh - 3);
        }
    void RenderMenu()
        {
        TInt n = Count(), cols = iPage == 3 ? 2 : 1, rows = iPage == 3 ? 9 : n;
        TInt rowh = Min(gH / (rows + 2), Max(SC(46), 22));
        TInt total = rowh * rows, pw = gW * (iPage == 3 ? 97 : 90) / 100, x = (gW - pw) / 2;
        TInt y0 = Max(SC(34) + 2, (gH - total - SC(78)) / 2 + SC(34));
        TInt colW = (pw - 8) / cols;
        if (iPage == 3 && !iNote.Length()) iNote.Copy(_L("Pilih aksi, lalu tekan OK"));
        TRect note;
        if (iNote.Length())
            {
            TInt w = Min(iFont->TextWidthInPixels(iNote) + 24, gW - 4);
            TInt ny = gH - Max(SC(42), 22);
            note = TRect((gW - w) / 2, ny, (gW + w) / 2, ny + 20);
            }
        iBmp->LockHeap();
        const TUint32* src = iBmp->DataAddress();
        TUint32* dst = iMenuBmp->DataAddress();
        TInt count = gStride * gH;
        for (TInt i = 0; i < count; i++)
            dst[i] = Blend(src[gFlip ? count - 1 - i : i] & 0xffffff, 0, 170);
        Box(dst, TRect(x, y0 - SC(34), x + pw, y0 + total + SC(10)), 6, 0x1C1E26, 256, 0x787882, 256);
        for (TInt i = 0; i < n; i++)
            {
            TBool sel = i == iSel, wait = iWait && IdAt(i) - 100 == iBtn;
            Box(dst, ItemRect(i, x, y0, pw, colW, rowh), 5,
                wait ? 0x965A28 : sel ? 0x3C5AAA : 0x2C2E3A, 256, sel ? 0xFFFFFF : 0x46485A, 256);
            }
        if (iNote.Length()) Box(dst, note, 6, iPage == 3 ? 0x14161E : 0x246E3E, 244, 0xFFFFFF, 210);
        iBmp->UnlockHeap();
        CFbsBitGc& gc = *iMenuGc;      // teks digambar setelah kunci bitmap dilepas
        gc.UseFont(iFont);
        // tanpa kuas: DrawText berkotak tidak boleh mengisi latarnya (sisa kuas hitam dari MakeFps)
        gc.SetBrushStyle(CGraphicsContext::ENullBrush);
        gc.SetPenStyle(CGraphicsContext::ESolidPen);
        TInt asc = iFont->AscentInPixels();
        gc.SetPenColor(TRgb(200, 210, 255));
        const TDesC& title = iPage == 0 ? _L("Menu") : iPage == 1 ? _L("Video") : iPage == 2 ? _L("Audio") : _L("Atur tombol fisik");
        gc.DrawText(title, TRect(x, y0 - SC(34) + 1, x + pw, y0 - 1), (SC(34) - 2 + asc) / 2 - 1, CGraphicsContext::ECenter);
        gc.SetPenColor(KRgbWhite);
        CFont* f = iPage == 3 ? iTiny : iFont;   // dua kolom: huruf lebih kecil
        gc.UseFont(f);
        for (TInt i = 0; i < n; i++)
            {
            TBuf<48> t; Label(IdAt(i), t);
            TRect in(ItemRect(i, x, y0, pw, colW, rowh));
            in.iTl.iX += cols > 1 ? 4 : 10; in.iBr.iX -= 1;
            gc.DrawText(t, in, (in.Height() + f->AscentInPixels()) / 2 - 1, CGraphicsContext::ELeft);
            }
        gc.UseFont(iFont);
        if (iNote.Length()) gc.DrawText(iNote, note, (note.Height() + asc) / 2 - 1, CGraphicsContext::ECenter);
        gc.DiscardFont();
        if (gFlip) { iMenuBmp->LockHeap(); Mirror(iMenuBmp->DataAddress()); iMenuBmp->UnlockHeap(); }
        }
    TBool State(TBool aSave)
        {
        iCoeEnv->FsSession().MkDirAll(_L("E:\\PS1\\saves\\"));
        TBuf8<128> path(_L8("E:\\PS1\\saves\\"));
        for (TInt i = 0; i < iName.Length(); i++) path.Append(iName[i]);
        path.AppendFormat(_L8(".st%d"), iSlot);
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
    void MakeFps()   // teks putih di atas hitam = peta ketebalan huruf (bitmap menu tak terpakai saat main)
        {
        TBuf<40> t; t.Format(_L("FPS %d  (gambar %d)"), iShownFps, iShownDrawn);
        CFbsBitGc& gc = *iMenuGc;
        iFpsW = Min(iFont->TextWidthInPixels(t) + 12, gW - 8);
        gc.UseFont(iFont);
        gc.SetBrushStyle(CGraphicsContext::ESolidBrush);
        gc.SetBrushColor(KRgbBlack); gc.SetPenStyle(CGraphicsContext::ENullPen);
        gc.DrawRect(TRect(0, 0, iFpsW, 20));
        gc.SetPenStyle(CGraphicsContext::ESolidPen); gc.SetPenColor(KRgbWhite);
        gc.DrawText(t, TPoint(6, (20 + iFont->AscentInPixels()) / 2 - 1));
        gc.DiscardFont();
        }
    void DrawFps()   // iBmp sudah dikunci (gOut): latar hitam tembus pandang, huruf hijau
        {
        if (!iFpsW) return;
        const TUint32* src = iMenuBmp->DataAddress();
        TInt x0 = gFlip ? gW - 6 - iFpsW : 6, y0 = gFlip ? gH - 26 : 6;
        Box(gOut, TRect(x0, y0, x0 + iFpsW, y0 + 20), 5, 0, 150, 0, 0);
        for (TInt y = 0; y < 20; y++)
            for (TInt x = 0; x < iFpsW; x++)
                {
                TInt cov = (src[y * gStride + x] >> 8) & 0xff;
                if (!cov) continue;
                TInt dx = 6 + x, dy = 6 + y;
                if (gFlip) { dx = gW - 1 - dx; dy = gH - 1 - dy; }
                TUint32& p = gOut[dy * gStride + dx];
                p = Blend(p, 0x78FF78, cov + (cov >> 7));
                }
        }
    static TInt Step(TAny* aSelf)
        {
        CGame* g = static_cast<CGame*>(aSelf);
        if (g->iQuit) { TCallBack cb = g->iDoneCb; cb.CallBack(); return 0; }
        if (g->iMenu) return 0;   // objek ini dihapus
        // jaga kecepatan asli PSX: tunggu bila emulasi terlalu cepat
        TUint32 now = User::NTickCount();
        g->iDueUs -= TInt(now - g->iLastMs) * 1000;
        g->iLastMs = now;
        if (g->iDueUs < -100000) g->iDueUs = 0;   // tertinggal jauh (menu/lambat): jangan dikejar
        if (g->iDueUs > 1000) User::After(g->iDueUs);
        g->iDueUs += g->iFrameUs;
        g->iBmp->LockHeap(); gOut = g->iBmp->DataAddress();
        TBool trace = g->iFrames < 3;   // hanya 3 frame pertama
        if (trace) Log(_L8("frame: run"));
        retro_run();
        if (trace) { Log(_L8("frame: ok")); g->iFrames++; }
        g->iCount++;
        TUint32 span = User::NTickCount() - g->iStatMs;   // tick S60v3 = 1 ms
        if (span >= 1000)
            {
            g->iShownFps = TInt((g->iCount * 1000 + span / 2) / span);
            g->iShownDrawn = TInt((gDrawn * 1000 + span / 2) / span);
            g->iCount = 0; gDrawn = 0; g->iStatMs += span;
            g->iRemake = ETrue;
            if (gAutoSkip)   // di bawah 90% kecepatan asli: lewati lebih banyak frame
                {
                TInt target = 1000000 / g->iFrameUs, old = gSkip;
                if (g->iShownFps * 10 < target * 9) gSkip = Min(4, gSkip + 1);
                else if (g->iShownFps * 100 >= target * 98) gSkip = Max(0, gSkip - 1);
                if (gSkip != old) gChanged = ETrue;
                }
            }
        g->iBmp->UnlockHeap();
        TBool fresh = gDrawn != g->iLastDrawn; g->iLastDrawn = gDrawn;
        if (gFps && fresh)
            {
            // menggambar teks harus di luar LockHeap
            if (g->iRemake) { g->iRemake = EFalse; g->MakeFps(); }
            g->iBmp->LockHeap(); gOut = g->iBmp->DataAddress();
            g->DrawFps();
            g->iBmp->UnlockHeap();
            }
        User::ResetInactivityTime();
        g->DrawNow();
        g->iCoeEnv->WsSession().Flush();
        return 1;
        }
    void Draw(const TRect&) const
        {
        SystemGc().BitBlt(TPoint(0, 0), iMenu ? iMenuBmp : iBmp);
        }
    CFbsBitmap* iBmp; CIdle* iIdle; TCallBack iDoneCb; TBool iQuit, iInit, iLoaded, iMenu, iArmed; TInt iSel, iPage, iSlot, iFrameUs, iDueUs; TUint32 iLastMs;
    CFbsBitmap* iMenuBmp; CFbsBitmapDevice* iMenuDev; CFbsBitGc* iMenuGc; CFont* iFont; CFont* iTiny;
    TBuf<80> iName; TBuf<40> iNote; TInt iFrames; TBool iWait; TInt iBtn, iCount, iShownFps, iShownDrawn, iFpsW; TBool iRemake; TInt iLastDrawn; TUint32 iStatMs;
    };
