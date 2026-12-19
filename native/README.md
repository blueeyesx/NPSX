# NPSX Native S60v3 frontend (work in progress)

This target is a separate Avkon/Symbian C++ application. It does not use Qt or qmake.
The existing Qt frontend in `src/` remains the visual/behavior reference and the E6
Symbian Anna target remains separate.

## Build
Use an installed S60 3rd Edition SDK (FP1/FP2) and GCCE toolchain:
```bat
cd native\group
bldmake bldfiles
abld build gcce urel
```

## Port status
- Native Avkon application entry point, document, AppUi and CCoeControl view scaffold: added.
- Native cover-flow rendering, game scanning, PS1 input mapping, settings, orientation,
  audio/video callbacks and PCSX-ReARMed core integration: not yet ported.
- This scaffold is not a playable emulator and is not yet a verified SIS build.
- Pre-FP1 requires a matching SDK/toolchain build and device validation; FP2 alone does
  not prove Pre-FP1 compatibility.

The Qt source tree is intentionally preserved as the design and behavior reference.
