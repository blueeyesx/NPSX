# NPSX - emulator PS1 untuk Symbian, oleh NRetro
# Target 1 (bawaan): Nokia E6 / Symbian^3 Anna  (Qt 4.7.4, Qt SDK 1.2.1)
# Target 2: S60 3rd Edition FP1/FP2 (N95 8GB, N82, N86, E72, C5)  ->  qmake CONFIG+=s60v3
#           Qt 4.6.3 (satu-satunya Qt yang ada untuk S60 3rd) + S60 3rd Ed FP2 SDK + Open C/C++.
#           S60 3rd Ed "Pre-FP1" (N73) TIDAK didukung Qt sama sekali -> tidak bisa memakai frontend ini.
s60v3 { QT += core gui } else { QT += core gui multimedia }
TARGET = NPSX
TEMPLATE = app
VERSION = 0.1.0

symbian {
    TARGET.UID3 = 0xE6A7C921            # ganti dgn UID dev/self-signed
    TARGET.CAPABILITY += UserEnvironment
    !s60v3: TARGET.EPOCHEAPSIZE = 0x400000 0x10000000
    TARGET.EPOCSTACKSIZE = 0x100000   # dynarec: compile_state (~64 KB) + pass* ada di stack
    DEFINES += SYMBIAN_BUILD

    s60v3 {
        # ARM1136JF-S (N95/N82/N86) dan ARM1176 (E72/C5): pakai -march=armv6 (tanpa 'k', ARM1136 awal
        # belum tentu punya ekstensi v6K). Float soft: OS S60 3rd belum terbukti menyalakan VFP untuk
        # aplikasi; core hampir tak memakai float (GTE/SPU/GPU Unai integer), jadi kerugiannya kecil.
        DEFINES += NPSX_S60V3
        QMAKE_CFLAGS_RELEASE += -O3 -march=armv6 -mtune=arm1136jf-s -mfloat-abi=soft -fomit-frame-pointer
        QMAKE_CXXFLAGS_RELEASE += -O3 -march=armv6 -mtune=arm1136jf-s -mfloat-abi=soft -fomit-frame-pointer
        TARGET.EPOCHEAPSIZE = 0x400000 0x2000000      # maks 32 MB: RAM N95/N82 hanya 64-128 MB
        LIBS += -lavkon -leikcore                      # SetOrientationL (landscape)
        s60pkg.pkg_prerules += "(0x2001E61C), 4, 6, 0, {\"Qt\"}"
        DEPLOYMENT += s60pkg
    } else {
    # Optimasi spesifik arsitektur ARM1176JZF-S + hardware VFP Nokia E6
    QMAKE_CFLAGS_RELEASE += -O3 -march=armv6k -mtune=arm1176jzf-s -mfloat-abi=softfp -mfpu=vfp -ffast-math -fomit-frame-pointer
    QMAKE_CXXFLAGS_RELEASE += -O3 -march=armv6k -mtune=arm1176jzf-s -mfloat-abi=softfp -mfpu=vfp -ffast-math -fomit-frame-pointer
    }

    # Static lib core hasil build patch symbian-platform
    MMP_RULES += "STATICLIBRARY pcsx_rearmed_libretro_symbian.lib"
    LIBS += -llibc -llibm -lmediaclientaudiostream -lws32 -lcone
    INCLUDEPATH += $$MW_LAYER_SYSTEMINCLUDE
    INCLUDEPATH += $$PWD/core/include
    ICON = icon.svg
    DEPLOYMENT.display_name = NPSX
    vendorinfo = "%{\"NRetro\"}" ":\"NRetro\""
    npsx_deployment.pkg_prerules += vendorinfo
    DEPLOYMENT += npsx_deployment
}

SOURCES += src/main.cpp src/core.cpp src/emuwidget.cpp src/coverflow.cpp src/library.cpp src/unwind_stubs.cpp src/filters.cpp src/symbian_jit.cpp src/symbian_audio.cpp
HEADERS += src/filters.h src/core.h src/emuwidget.h src/coverflow.h src/library.h src/orient.h
