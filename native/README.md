# NPSX Native S60v3 frontend (work in progress)

This target is a separate Avkon/Symbian C++ application. It does not use Qt or qmake.
The existing Qt frontend in `src/` remains the visual/behavior reference and the E6
Symbian Anna target remains separate.

## Build with RetroSym

The GitHub Actions workflow `.github/workflows/build-s60v3.yml` checks out
`RetroSym/symbian-s60v3-toolchain`, installs its Linux dependencies, runs
`setup.sh`, then builds this target with GCCE.

For a local Linux shell after setting up RetroSym:

```sh
# FP2
. /path/to/symbian-s60v3-toolchain/env.sh

# Or FP1
. /path/to/symbian-s60v3-toolchain/env-fp1.sh

cd native/group
bldmake bldfiles
abld build gcce urel
```

Select FP1 or FP2 in the workflow's manual run options. This toolchain repository
does not include the initial S60 3rd Edition (Pre-FP1 / S60 3.0) SDK.

## Port status

- Native Avkon application entry point, document, AppUi and CCoeControl view scaffold: added.
- Avkon launcher registration resources (`NPSX.rss`, `NPSX_reg.rss`) are now included in the MMP build. The launcher caption is `NPSX`; no custom icon is bundled yet.
- Native cover-flow rendering, game scanning, PS1 input mapping, settings, orientation,
  audio/video callbacks and PCSX-ReARMed core integration: not yet ported.
- The current output is an EXE scaffold only. It is not a playable emulator.
- Native S60v3 uses application UID3 `0xE6A7C922`; the separate Nokia E6 Qt target keeps
  `0xE6A7C921`, so the two application identities do not collide.
- SIS packaging is still pending: this RetroSym setup deliberately skips `makesis`
  (its legacy build needs OpenSSL 1.0). The Avkon registration resources and launcher
  caption are now present, but a custom AIF/MBM icon and a working SIS creation/signing
  step are not yet included. The resources have not yet been validated by a successful
  SDK build; do not distribute the EXE as if it were an installable SIS.
- Pre-FP1 requires a separate matching SDK/toolchain and device validation; FP1/FP2
  builds do not prove Pre-FP1 compatibility.

The Qt source tree is intentionally preserved as the design and behavior reference.
All work remains on branch `S60v3`; do not merge these changes into `main`.
