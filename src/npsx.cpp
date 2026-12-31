// NPSX native S60v3 FP1/FP2 (tanpa Qt) - tahap 1: layar library cover-flow.
// Tata letak dan warna disalin dari coverflow.cpp.
#include <eikstart.h>
#include <eikenv.h>
#include <avkon.hrh>
#include <aknapp.h>
#include <akndoc.h>
#include <aknappui.h>
#include <aknutils.h>
#include <aknnotewrappers.h>
#include <coecntrl.h>
#include <fbs.h>
#include <bitdev.h>
#include <bitstd.h>
#include <f32file.h>
#include <e32math.h>
#include <imageconversion.h>

const TUid KUidNpsx = { 0xE6A7C921 };
const TInt KArt = 160;   // ukuran cover tersimpan (mendekati ukuran tampil)

struct TGame { TFileName iPath; TBuf<80> iTitle; TUint32 iArt[KArt * KArt]; };

// Log langkah ke C:\Data\npsx.log untuk mencari titik aplikasi keluar
static void Log(const TDesC8& aMsg, TBool aNew = EFalse)
    {
    _LIT(KLog, "C:\\Data\\npsx.log");
    RFs fs; RFile f;
    if (fs.Connect() != KErrNone) return;
    TInt err = aNew ? KErrNotFound : f.Open(fs, KLog, EFileWrite);
    if (err != KErrNone) err = f.Replace(fs, KLog, EFileWrite);
    if (err == KErrNone)
        {
        TInt pos = 0; f.Seek(ESeekEnd, pos);
        f.Write(aMsg); f.Write(_L8("\r\n")); f.Flush(); f.Close();
        }
    fs.Close();
    }

class CWaiter : public CActive
    {
public:
    CWaiter() : CActive(EPriorityStandard) { CActiveScheduler::Add(this); }
    ~CWaiter() { Cancel(); }
    TInt Wait() { SetActive(); iWait.Start(); return iStatus.Int(); }
private:
    void RunL() { iWait.AsyncStop(); }
    void DoCancel() {}
    CActiveSchedulerWait iWait;
    };

static TUint32 Mix(TUint32 d, TUint32 s, TInt a)   // a = 0..256
    {
    TUint32 rb = (((s & 0xff00ff) * a + (d & 0xff00ff) * (256 - a)) >> 8) & 0xff00ff;
    TUint32 g  = (((s & 0x00ff00) * a + (d & 0x00ff00) * (256 - a)) >> 8) & 0x00ff00;
    return rb | g;
    }

static CFbsBitmap* NewBitmapLC(const TSize& aSize)
    {
    CFbsBitmap* b = new (ELeave) CFbsBitmap;
    CleanupStack::PushL(b);
    User::LeaveIfError(b->Create(aSize, EColor16MU));
    return b;
    }

// Ambil isi bitmap ke iArt 128x128 (diregang persegi, sama seperti aslinya)
static void Resample(CFbsBitmap& aBmp, TUint32* aOut)
    {
    TSize s = aBmp.SizeInPixels();
    TInt stride = CFbsBitmap::ScanLineLength(s.iWidth, EColor16MU) / 4;
    aBmp.LockHeap();
    const TUint32* src = aBmp.DataAddress();
    for (TInt y = 0; y < KArt; y++)
        {
        TInt y0 = y * s.iHeight / KArt, y1 = Max(y0 + 1, (y + 1) * s.iHeight / KArt);
        for (TInt x = 0; x < KArt; x++)
            {
            TInt x0 = x * s.iWidth / KArt, x1 = Max(x0 + 1, (x + 1) * s.iWidth / KArt);
            TUint32 r = 0, g = 0, b = 0;
            for (TInt j = y0; j < y1; j++)
                for (TInt i = x0; i < x1; i++)
                    {
                    TUint32 c = src[j * stride + i];
                    r += (c >> 16) & 0xff; g += (c >> 8) & 0xff; b += c & 0xff;
                    }
            TInt num = (y1 - y0) * (x1 - x0);
            aOut[y * KArt + x] = ((r / num) << 16) | ((g / num) << 8) | (b / num);
            }
        }
    aBmp.UnlockHeap();
    }

static void LoadCoverL(RFs& aFs, const TDesC& aFile, TUint32* aOut)
    {
    Log(_L8("cover: buka decoder"));
    CImageDecoder* dec = CImageDecoder::FileNewL(aFs, aFile);
    CleanupStack::PushL(dec);
    TSize s = dec->FrameInfo(0).iOverallSizeInPixels;
    TInt n = 0;
    while (n < 3 && (s.iWidth >> (n + 1)) >= KArt * 2 && (s.iHeight >> (n + 1)) >= KArt * 2) n++;
    TSize t((s.iWidth + (1 << n) - 1) >> n, (s.iHeight + (1 << n) - 1) >> n);
    CFbsBitmap* bmp = NewBitmapLC(t);
    CWaiter* w = new (ELeave) CWaiter;
    CleanupStack::PushL(w);
    Log(_L8("cover: konversi"));
    dec->Convert(&w->iStatus, *bmp);
    User::LeaveIfError(w->Wait());
    Resample(*bmp, aOut);
    CleanupStack::PopAndDestroy(3, dec);
    }

#include "game.h"

class CFlow : public CCoeControl
    {
public:
    TBool iFlip;    // tampilan diputar 180 derajat
    TBool iReady;   // EFalse selama game & cover masih dimuat
    void ConstructL(const TRect& aRect)
        {
        CreateWindowL();
        iTick = CPeriodic::NewL(CActive::EPriorityStandard);
        CWsScreenDevice* d = iCoeEnv->ScreenDevice();
        TFontSpec f1(_L("Nokia Sans S60"), 19);
        User::LeaveIfError(d->GetNearestFontToDesignHeightInPixels(iSmall, f1));
        TFontSpec f2(_L("Nokia Sans S60"), 19);
        f2.iFontStyle.SetStrokeWeight(EStrokeWeightBold);
        User::LeaveIfError(d->GetNearestFontInPixels(iBig, f2));
        TFontSpec f3(_L("Nokia Sans S60"), 13);
        User::LeaveIfError(d->GetNearestFontInPixels(iTiny, f3));
        SetRect(aRect);
        ActivateL();
        }
    ~CFlow()
        {
        delete iGame; delete iTick; delete iGc; delete iDev; delete iBack;
        iGames.ResetAndDestroy();
        if (iSmall) iCoeEnv->ScreenDevice()->ReleaseFont(iSmall);
        if (iBig) iCoeEnv->ScreenDevice()->ReleaseFont(iBig);
        if (iTiny) iCoeEnv->ScreenDevice()->ReleaseFont(iTiny);
        }
    void ScanL()
        {
        Render();   // layar pembuka dulu
        iCoeEnv->WsSession().Flush();
        RFs& fs = iCoeEnv->FsSession();
        _LIT(KE, "E:\\PS1\\"); _LIT(KF, "F:\\PS1\\"); _LIT(KC, "C:\\Data\\PS1\\");
        ScanDirL(fs, KE); ScanDirL(fs, KF); ScanDirL(fs, KC);
        iReady = ETrue;
        Log(_L8("gambar daftar"));
        Render();
        Log(_L8("daftar tampil"));
        }
    void ScanGagal() { iReady = ETrue; Render(); }
    void SizeChanged()
        {
        delete iGc; iGc = NULL; delete iDev; iDev = NULL; delete iBack; iBack = NULL;
        iBack = new CFbsBitmap;
        if (!iBack || iBack->Create(Size(), EColor16MU) != KErrNone) { delete iBack; iBack = NULL; return; }
        TRAPD(err, iDev = CFbsBitmapDevice::NewL(iBack));
        if (err != KErrNone || iDev->CreateContext(iGc) != KErrNone) return;
        Render();
        }
    TKeyResponse OfferKeyEventL(const TKeyEvent& aKey, TEventCode aType)
        {
        if (iGame) return iGame->OfferKeyEventL(aKey, aType);
        if (aType != EEventKey || !iReady) return EKeyWasNotConsumed;
        TInt n = iGames.Count();
        if (aKey.iScanCode == EStdKeyDevice0 || aKey.iScanCode == EStdKeyDevice1)
            {
            // diputar ke landscape (N95): kiri. Potret & landscape bawaan (E72): kanan.
            TBool left = Size().iWidth > Size().iHeight &&
                AknLayoutUtils::CbaLocation() != AknLayoutUtils::EAknCbaLocationBottom;
            if (iFlip) left = !left;
            if (aKey.iScanCode == (left ? EStdKeyDevice0 : EStdKeyDevice1)) Quit();
            return EKeyWasConsumed;
            }
        switch (aKey.iCode)
            {
            case EKeyLeftArrow:  Go(iTarget + (iFlip ? 1 : -1)); break;
            case EKeyRightArrow: Go(iTarget + (iFlip ? -1 : 1)); break;
            case EKeyDevice3: case EKeyEnter:
                if (n)
                    {
                    StartL(TInt(iTarget + 0.5));
                    }
                break;
            case EKeyBackspace: case EKeyEscape:    // Clear / Backspace
                Quit(); break;
            case '*':   // Auto -> Potret -> Landscape -> Potret terbalik -> Landscape terbalik
                {
                iOrient = (iOrient + 1) % 5;
                iFlip = iOrient >= 3;
                static_cast<CAknAppUi*>(CEikonEnv::Static()->EikAppUi())->SetOrientationL(
                    (iOrient == 1 || iOrient == 3) ? CAknAppUiBase::EAppUiOrientationPortrait :
                    (iOrient == 2 || iOrient == 4) ? CAknAppUiBase::EAppUiOrientationLandscape :
                                   CAknAppUiBase::EAppUiOrientationUnspecified);
                Render();
                break;
                }
            default: return EKeyWasNotConsumed;
            }
        return EKeyWasConsumed;
        }
private:
    CGame* iGame;
    CAknAppUi* Ui() { return static_cast<CAknAppUi*>(CEikonEnv::Static()->EikAppUi()); }
    void StartL(TInt aIndex)
        {
        iTick->Cancel();
        CGame* g = new (ELeave) CGame;
        TBool ok = EFalse;
        TRAPD(err, ok = g->ConstructL(Rect(), iGames[aIndex]->iPath, iFlip, TCallBack(Done, this)));
        if (err != KErrNone || !ok)
            {
            delete g;
            CAknInformationNote* note = new (ELeave) CAknInformationNote;
            note->ExecuteLD(_L("Game gagal dimuat"));
            return;
            }
        iGame = g;
        }
    static TInt Done(TAny* aSelf)
        {
        CFlow& f = *static_cast<CFlow*>(aSelf);
        delete f.iGame; f.iGame = NULL;
        f.DrawNow();
        return 0;
        }
    void Quit()
        {
        Log(_L8("keluar dari library"));
        iTick->Cancel();
        static_cast<CAknAppUi*>(CEikonEnv::Static()->EikAppUi())->RunAppShutter();
        }
    void ScanDirL(RFs& aFs, const TDesC& aDir)
        {
        CDir* list = NULL;
        if (aFs.GetDir(aDir, KEntryAttNormal, ESortByName, list) != KErrNone) return;
        CleanupStack::PushL(list);
        for (TInt i = 0; i < list->Count(); i++)
            {
            const TDesC& name = (*list)[i].iName;
            TParsePtrC p(name);
            TPtrC ext = p.Ext();
            if (ext.CompareF(_L(".cue")) && ext.CompareF(_L(".iso")) && ext.CompareF(_L(".img")) &&
                ext.CompareF(_L(".chd")) && ext.CompareF(_L(".pbp")) && ext.CompareF(_L(".bin"))) continue;
            if (p.Name().Left(4).CompareF(_L("scph")) == 0) continue;   // BIOS, bukan game
            TFileName base(aDir); base.Append(p.Name());
            if (!ext.CompareF(_L(".bin")))
                {
                TFileName cue(base); cue.Append(_L(".cue"));
                TEntry e;
                if (aFs.Entry(cue, e) == KErrNone) continue;
                }
            TGame* g = new (ELeave) TGame;
            CleanupStack::PushL(g);
            g->iPath = aDir; g->iPath.Append(name);
            g->iTitle = p.Name().Left(80);
            TBuf8<256> n8; n8.Copy(name.Left(256)); Log(n8);   // game yang sedang dimuat
            TBool ok = EFalse;
            Log(_L8("cek cover"));
            const TText* const exts[] = { _S(".jpg"), _S(".png"), _S(".jpeg") };
            for (TInt k = 0; k < 3 && !ok; k++)
                {
                TFileName c(base); c.Append(TPtrC(exts[k]));
                TEntry ce;
                if (aFs.Entry(c, ce) != KErrNone) continue;   // tidak ada: jangan sampai leave
                TRAPD(err, LoadCoverL(aFs, c, g->iArt));
                ok = (err == KErrNone);
                }
            Log(ok ? _L8("cover ok") : _L8("buat gambar pengganti"));
            if (!ok) PlaceholderL(*g);
            Log(_L8("gambar siap"));
            iGames.AppendL(g);
            CleanupStack::Pop(g);
            }
        CleanupStack::PopAndDestroy(list);
        }
    enum { KText = 128 };
    void PlaceholderL(TGame& aGame)
        {
        Log(_L8("pengganti: bitmap"));
        CFbsBitmap* b = NewBitmapLC(TSize(KText, KText));
        CFbsBitmapDevice* d = CFbsBitmapDevice::NewL(b);
        CleanupStack::PushL(d);
        CFbsBitGc* gc = NULL;
        User::LeaveIfError(d->CreateContext(gc));
        gc->SetBrushStyle(CGraphicsContext::ESolidBrush);
        gc->SetBrushColor(TRgb(30, 60, 90));
        gc->Clear();
        Log(_L8("pengganti: teks"));
        gc->UseFont(iSmall);
        gc->SetPenColor(KRgbWhite);
        TPtrC rest(aGame.iTitle);
        TPtrC line[5];
        TInt n = 0;
        while (rest.Length() && n < 5)
            {
            TInt fit = Max(1, iSmall->TextCount(rest, KText - 8));
            if (fit < rest.Length())
                {
                TInt sp = rest.Left(fit + 1).LocateReverse(' ');
                if (sp > 0) fit = sp;
                }
            line[n++].Set(rest.Left(fit));
            rest.Set(rest.Mid(fit));
            while (rest.Length() && rest[0] == ' ') rest.Set(rest.Mid(1));
            }
        for (TInt i = 0; i < n; i++)
            {
            TInt y = (KText - n * 22) / 2 + i * 22;
            gc->DrawText(line[i], TRect(4, y, KText - 4, y + 22), 17, CGraphicsContext::ECenter);
            }
        gc->DiscardFont();
        delete gc;
        Resample(*b, aGame.iArt);
        CleanupStack::PopAndDestroy(2, b);
        }
    void Go(TReal aTo)
        {
        iTarget = Max(0.0, Min(aTo, TReal(iGames.Count() - 1)));
        if (!iTick->IsActive()) iLast = User::NTickCount();
        if (!iTick->IsActive()) iTick->Start(33000, 33000, TCallBack(Tick, this));
        }
    static TInt Tick(TAny* aSelf)
        {
        CFlow& s = *static_cast<CFlow*>(aSelf);
        // kalau satu frame lambat digambar, langkahnya dikejar agar kecepatan geser tetap
        TUint32 now = User::NTickCount();
        TInt frames = Max(1, Min(6, TInt((now - s.iLast) / 33)));
        s.iLast = now;
        TReal d = 0;
        while (frames--) { d = s.iTarget - s.iPos; s.iPos += d * 0.3; }
        if (Abs(s.iTarget - s.iPos) < 0.01) { s.iPos = s.iTarget; s.iTick->Cancel(); }
        s.Render();
        return 1;
        }
    // Kotak berskala dengan alpha. aArt==NULL: warna polos. aMirror: pantulan 18% bawah.
    void Blit(const TRect& aR, const TUint32* aArt, TUint32 aColor, TInt aAlpha, TBool aMirror)
        {
        TSize s = iBack->SizeInPixels();
        TInt stride = CFbsBitmap::ScanLineLength(s.iWidth, EColor16MU) / 4;
        TInt w = aR.Width(), h = aR.Height();
        if (w <= 0 || h <= 0) return;
        TInt x0 = Max(0, aR.iTl.iX), x1 = Min(s.iWidth, aR.iBr.iX);
        TInt y0 = Max(0, aR.iTl.iY), y1 = Min(s.iHeight, aR.iBr.iY);
        TInt du = (KArt << 16) / w, dv = (KArt << 16) / h;   // fixed point 16.16
        iBack->LockHeap();
        TUint32* dst = iBack->DataAddress();
        for (TInt y = y0; y < y1; y++)
            {
            TInt v = ((y - aR.iTl.iY) * dv) >> 16;
            if (aMirror) v = KArt - 1 - v * 18 / 100;
            const TUint32* src = aArt ? aArt + v * KArt : NULL;
            TUint32* p = dst + y * stride + x0;
            TInt u = (x0 - aR.iTl.iX) * du;
            TInt count = x1 - x0;
            if (!src)
                for (; count > 0; count--, p++) *p = Mix(*p, aColor, aAlpha);
            else if (!iTick->IsActive())   // diam: halus (bilinear)
                {
                TInt vv = Max(0, (y - aR.iTl.iY) * dv + dv / 2 - 0x8000);
                if (aMirror) vv = Max(0, ((KArt - 1) << 16) - vv * 18 / 100);
                TInt v0 = vv >> 16, v1 = Min(KArt - 1, v0 + 1), fy = (vv >> 8) & 0xff;
                TInt uu = u + du / 2 - 0x8000;
                for (; count > 0; count--, p++, uu += du)
                    {
                    TInt c = Max(0, uu);
                    TInt u0 = c >> 16, u1 = Min(KArt - 1, u0 + 1), fx = (c >> 8) & 0xff;
                    TUint32 t = Mix(aArt[v0 * KArt + u0], aArt[v0 * KArt + u1], fx);
                    TUint32 m = Mix(aArt[v1 * KArt + u0], aArt[v1 * KArt + u1], fx);
                    *p = Mix(*p, Mix(t, m, fy), aAlpha);
                    }
                }
            else if (aAlpha >= 256)   // cover tengah: salin langsung
                for (; count > 0; count--, p++, u += du) *p = src[u >> 16];
            else
                for (; count > 0; count--, p++, u += du) *p = Mix(*p, src[u >> 16], aAlpha);
            }
        iBack->UnlockHeap();
        }
    // Kotak sudut bulat anti-alias: isi + tepi 1,5 px (alpha 0..256)
    void RoundBox(const TRect& aR, TReal aRad, TUint32 aFill, TInt aFillA, TUint32 aEdge, TInt aEdgeA)
        {
        TSize s = iBack->SizeInPixels();
        TInt stride = CFbsBitmap::ScanLineLength(s.iWidth, EColor16MU) / 4;
        TReal hw = aR.Width() / 2.0, hh = aR.Height() / 2.0;
        iBack->LockHeap();
        TUint32* dst = iBack->DataAddress();
        for (TInt y = Max(0, aR.iTl.iY); y < Min(s.iHeight, aR.iBr.iY); y++)
            for (TInt x = Max(0, aR.iTl.iX); x < Min(s.iWidth, aR.iBr.iX); x++)
                {
                TReal qx = Abs(x + 0.5 - aR.iTl.iX - hw) - (hw - aRad);
                TReal qy = Abs(y + 0.5 - aR.iTl.iY - hh) - (hh - aRad);
                TReal d = Max(qx, qy);
                if (qx > 0 && qy > 0) Math::Sqrt(d, qx * qx + qy * qy);
                d -= aRad;
                TReal cov = Max(0.0, Min(1.0, 0.5 - d));
                if (cov <= 0) continue;
                TUint32& p = dst[y * stride + x];
                p = Mix(p, aFill, TInt(cov * aFillA));
                TReal edge = cov * Max(0.0, Min(1.0, d + 2.0));
                p = Mix(p, aEdge, TInt(edge * aEdgeA));
                }
        iBack->UnlockHeap();
        }
    // Garis halus tebal 3 px (putih), ujung bulat
    void Line(TReal x0, TReal y0, TReal x1, TReal y1)
        {
        TSize s = iBack->SizeInPixels();
        TInt stride = CFbsBitmap::ScanLineLength(s.iWidth, EColor16MU) / 4;
        TReal vx = x1 - x0, vy = y1 - y0, l2 = vx * vx + vy * vy;
        iBack->LockHeap();
        TUint32* dst = iBack->DataAddress();
        for (TInt y = Max(0, TInt(Min(y0, y1)) - 3); y < Min(s.iHeight, TInt(Max(y0, y1)) + 4); y++)
            for (TInt x = Max(0, TInt(Min(x0, x1)) - 3); x < Min(s.iWidth, TInt(Max(x0, x1)) + 4); x++)
                {
                TReal qx = x + 0.5 - x0, qy = y + 0.5 - y0;
                TReal t = l2 > 0 ? Max(0.0, Min(1.0, (qx * vx + qy * vy) / l2)) : 0.0;
                TReal dx = qx - t * vx, dy = qy - t * vy, len;
                Math::Sqrt(len, dx * dx + dy * dy);
                TReal cv = Min(1.0, 2.0 - len);   // tebal 3 px
                if (cv > 0) dst[y * stride + x] = Mix(dst[y * stride + x], 0xffffff, TInt(cv * 256));
                }
        iBack->UnlockHeap();
        }
    void Text(const CFont* aFont, const TDesC& aText, TInt aTop, TInt aHeight, TRgb aColor)
        {
        TInt w = Size().iWidth - 32;
        TBuf<81> t(aText);
        TInt fit = aFont->TextCount(t, w);
        if (fit < t.Length() && fit > 1) { t.SetLength(fit - 1); t.Append(TChar(0x2026)); }
        iGc->UseFont(aFont);
        iGc->SetPenColor(aColor);
        iGc->DrawText(t, TRect(16, aTop, 16 + w, aTop + aHeight),
                      (aHeight - aFont->HeightInPixels()) / 2 + aFont->AscentInPixels(), CGraphicsContext::ECenter);
        iGc->DiscardFont();
        }
    // Putar buffer 180 derajat (urutan piksel dibalik) lalu tampilkan
    void Show()
        {
        if (iFlip)
            {
            TSize sz = iBack->SizeInPixels();
            TInt stride = CFbsBitmap::ScanLineLength(sz.iWidth, EColor16MU) / 4;
            iBack->LockHeap();
            TUint32* px = iBack->DataAddress();
            for (TInt y = 0; y < (sz.iHeight + 1) / 2; y++)
                {
                TUint32* top = px + y * stride;
                TUint32* bot = px + (sz.iHeight - 1 - y) * stride;
                TInt count = (top == bot) ? sz.iWidth / 2 : sz.iWidth;
                for (TInt x = 0; x < count; x++)
                    {
                    TUint32 t = top[x];
                    top[x] = bot[sz.iWidth - 1 - x];
                    bot[sz.iWidth - 1 - x] = t;
                    }
                }
            iBack->UnlockHeap();
            }
        DrawNow();
        }
    void Render()
        {
        if (!iBack || !iGc) return;
        TInt W = Size().iWidth, H = Size().iHeight, n = iGames.Count();
        iGc->SetBrushStyle(CGraphicsContext::ESolidBrush);
        iGc->SetBrushColor(KRgbBlack);
        iGc->Clear();

        if (!iReady)
            {
            Text(iBig, _L("NPSX"), H / 2 - 16, 32, KRgbWhite);
            Show();
            return;
            }

        // Tombol keluar di pojok kanan bawah
        TRect er(TPoint(W - 40, H - 35), TSize(32, 27));
        RoundBox(er, 10, 0xffffff, 28, 0xffffff, 110);

        // Ikon "kembali" melengkung ala NGBA
        TReal mx = er.Center().iX + 3, ccx = er.Center().iX, k = 6;
        TReal tx = ccx - k * 1.15, top = er.Center().iY - k * 0.35, r = k * 0.65, my = top + r;
        Line(tx, top, tx + r, top - r);
        Line(tx, top, tx + r, top + r);
        Line(tx, top, mx, top);
        TReal px = mx, py = top;
        for (TInt q = 1; q <= 10; q++)
            {
            TReal a = -1.5708 + 3.14159 * q / 10, cs_, sn_;
            Math::Cos(cs_, a); Math::Sin(sn_, a);
            Line(px, py, mx + r * cs_, my + r * sn_);
            px = mx + r * cs_; py = my + r * sn_;
            }
        Line(px, py, ccx - k * 0.5, py);
        TBool wide = W > H;

        if (!n)
            {
            Text(iTiny, _L("Tidak ada game."), H / 2 - 12, 12, KRgbWhite);
            Text(iTiny, _L("Taruh game di E:\\PS1\\"), H / 2 + 6, 12, KRgbWhite);
            }
        else
            {
            TInt idx = Max(0, Min(TInt(iTarget + 0.5), n - 1));
            TInt mid = Max(0, Min(TInt(iPos + 0.5), n - 1));
            Text(wide ? iTiny : iSmall, _L("NPSX"), wide ? 0 : 12, wide ? 16 : 24, TRgb(220, 220, 220));
            Text(iBig, iGames[idx]->iTitle, wide ? 14 : 38, wide ? 32 : 36, KRgbWhite);
            TInt cs = wide ? Min(H * 67 / 100, W / 2) : KArt;   // potret 160 px = ukuran tersimpan, tajam
            TInt cx = W / 2, cy = wide ? Max(H * 54 / 100, 40 + cs / 2) : H * 52 / 100;   // landscape = NGBA
            // urutan gambar: kiri jauh, kanan jauh, lalu tengah
            for (TInt i = Max(0, mid - 3); i < mid; i++) Cover(i, cs, cx, cy);
            for (TInt j = Min(n - 1, mid + 3); j >= mid; j--) Cover(j, cs, cx, cy);
            }

        TReal ratio = n > 1 ? iPos / (n - 1) : 0.5;
        TRect pill(TPoint((W - 80) / 2 + TInt(54 * ratio), H - 8), TSize(26, 5));
        RoundBox(pill, 2.5, 0x6e87a0, 140, 0xb4c8dc, 140);
        Show();
        }
    void Cover(TInt i, TInt cs, TInt cx, TInt cy)
        {
        TReal off = i - iPos, a = Abs(off);
        TReal op = 1.0 - 0.36 * a;
        if (op <= 0.01) return;
        TInt w = TInt(cs * (0.34 + 0.66 / (1.0 + 0.65 * a)) +
                      (Size().iWidth > Size().iHeight ? 0.0 : 0.5));   // potret: jangan jadi 159
        TInt dx = TInt(cs * 0.41 * a / (1.0 + 0.16 * a));
        TInt x = cx + (off < 0 ? -dx : dx);
        TRect r(TPoint(x - w / 2, cy - w / 2), TSize(w, w));
        Blit(r, iGames[i]->iArt, 0, TInt(op * 256), EFalse);
        if (a <= 2.3)
            {
            TRect rr(TPoint(r.iTl.iX, r.iBr.iY + 2), TSize(w, w * 18 / 100));
            Blit(rr, iGames[i]->iArt, 0, TInt(Max(0.04, 0.24 - 0.08 * a) * op * 256), ETrue);
            }
        }
    void Draw(const TRect&) const
        {
        if (iBack) SystemGc().BitBlt(TPoint(0, 0), iBack);
        }
    CFbsBitmap* iBack; CFbsBitmapDevice* iDev; CFbsBitGc* iGc;
    CFont* iSmall; CFont* iBig; CFont* iTiny; CPeriodic* iTick;
    RPointerArray<TGame> iGames;
    TReal iPos, iTarget; TInt iOrient; TUint32 iLast;
    };

class CNpsxUi : public CAknAppUi
    {
public:
    void ConstructL()
        {
        BaseConstructL(EAknEnableSkin);
        SetKeyBlockMode(ENoKeyBlock);   // beberapa tombol bisa ditekan bersamaan
        iFlow = new (ELeave) CFlow;
        iFlow->SetMopParent(this);
        iFlow->ConstructL(Screen());
        AddToStackL(iFlow);
        Log(_L8("UI siap"));
        iBoot = CIdle::NewL(CActive::EPriorityLow);   // muat daftar SETELAH aplikasi selesai disiapkan
        iBoot->Start(TCallBack(Boot, this));
        }
    ~CNpsxUi() { delete iBoot; if (iFlow) { RemoveFromStack(iFlow); delete iFlow; } }
    void HandleResourceChangeL(TInt aType)
        {
        CAknAppUi::HandleResourceChangeL(aType);
        if (aType == KEikDynamicLayoutVariantSwitch && iFlow) iFlow->SetRect(Screen());
        }
    void HandleCommandL(TInt aCommand) { if (aCommand == EEikCmdExit) Exit(); }
private:
    static TRect Screen()
        {
        TRect r;
        AknLayoutUtils::LayoutMetricsRect(AknLayoutUtils::EScreen, r);
        return r;
        }
    static TInt Boot(TAny* aSelf)
        {
        CNpsxUi& u = *static_cast<CNpsxUi*>(aSelf);
        Log(_L8("memuat daftar game"));
        TRAPD(uji, User::Leave(KErrNotFound));
        Log(uji == KErrNotFound ? _L8("uji leave ok") : _L8("uji leave gagal"));
        TRAPD(err, u.iFlow->ScanL());
        TBuf8<32> m; m.Format(_L8("selesai, kode %d"), err); Log(m);
        if (err != KErrNone) u.iFlow->ScanGagal();
        return 0;
        }
    CFlow* iFlow;
    CIdle* iBoot;
    };

class CNpsxDoc : public CAknDocument
    {
public:
    CNpsxDoc(CEikApplication& a) : CAknDocument(a) {}
    CEikAppUi* CreateAppUiL() { return new (ELeave) CNpsxUi; }
    };
class CNpsxApp : public CAknApplication
    {
    TUid AppDllUid() const { return KUidNpsx; }
    CApaDocument* CreateDocumentL() { return new (ELeave) CNpsxDoc(*this); }
    };
static CApaApplication* NewApp() { return new CNpsxApp; }
GLDEF_C TInt E32Main() { Log(_L8("mulai"), ETrue); return EikStart::RunApplication(NewApp); }
