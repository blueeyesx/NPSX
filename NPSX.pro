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
    # Static lib core hasil build patch symbian-platform
    # Core adalah static library (.a). Symbian menganggap -lNAMA sebagai import library (.dso),
    # jadi tautkan lewat STATICLIBRARY (file .lib disalin ke epoc32/release/armv5/urel oleh CI).
    MMP_RULES += "STATICLIBRARY pcsx_rearmed_libretro_symbian.lib"
    LIBS += -llibc -llibm
    INCLUDEPATH += $$PWD/core/include   # salin deps/libretro-common/include/libretro.h
    ICON = icon.svg
    DEPLOYMENT.display_name = NPSX
    vendorinfo = "%{\"NRetro\"}" ":\"NRetro\""
    npsx_deployment.pkg_prerules += vendorinfo
    DEPLOYMENT += npsx_deployment
    # Orientasi landscape dikunci di main.cpp
}

SOURCES += src/main.cpp src/core.cpp src/emuwidget.cpp src/coverflow.cpp src/library.cpp src/unwind_stubs.cpp
HEADERS += src/core.h src/emuwidget.h src/coverflow.h src/library.h
