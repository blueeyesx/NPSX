# NPSX - emulator PS1 untuk Symbian Anna, oleh NRetro
# Nokia E6 / Symbian^3 Anna  (Qt 4.7.4, Qt SDK + Nokia Qt SDK 1.2)
QT += core gui multimedia
TARGET = NPSX
TEMPLATE = app
VERSION = 0.1.0

symbian {
    TARGET.UID3 = 0xE1A2B3C4            # ganti dgn UID dev/self-signed
    TARGET.CAPABILITY += UserEnvironment
    TARGET.EPOCHEAPSIZE = 0x400000 0x10000000
    TARGET.EPOCSTACKSIZE = 0x14000
    DEFINES += SYMBIAN_BUILD

    # Optimasi spesifik arsitektur ARM1176JZF-S + hardware VFP + mode ARM 32-bit
    QMAKE_CFLAGS_RELEASE += -O3 -march=armv6k -mtune=arm1176jzf-s -mfloat-abi=softfp -mfpu=vfp -marm -ffast-math -fomit-frame-pointer -fno-strict-aliasing
    QMAKE_CXXFLAGS_RELEASE += -O3 -march=armv6k -mtune=arm1176jzf-s -mfloat-abi=softfp -mfpu=vfp -marm -ffast-math -fomit-frame-pointer -fno-strict-aliasing

    # Static lib core hasil build patch symbian-platform
    MMP_RULES += "STATICLIBRARY pcsx_rearmed_libretro_symbian.lib"
    LIBS += -llibc -llibm
    INCLUDEPATH += $$PWD/core/include
    ICON = icon.svg
    DEPLOYMENT.display_name = NPSX
    vendorinfo = "%{\"NRetro\"}" ":\"NRetro\""
    npsx_deployment.pkg_prerules += vendorinfo
    DEPLOYMENT += npsx_deployment
}

SOURCES += src/main.cpp src/core.cpp src/emuwidget.cpp src/coverflow.cpp src/library.cpp src/unwind_stubs.cpp
HEADERS += src/core.h src/emuwidget.h src/coverflow.h src/library.h
