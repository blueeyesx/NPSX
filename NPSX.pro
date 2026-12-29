# NPSX - emulator PS1 untuk Symbian Anna, oleh NRetro
# Nokia E6 / Symbian^3 Anna  (Qt 4.7.4, Qt SDK + Nokia Qt SDK 1.2)
QT += core gui multimedia
# GPU OpenGL ES (Menu > CPU > GPU OpenGL ES). Bila build gagal karena QtOpenGL tidak ada di SDK,
# hapus dua baris di bawah: aplikasi tetap jadi, menu GPU menampilkan "tidak ada di build ini".
QT += opengl
DEFINES += NPSX_GL
symbian: LIBS += -llibGLESv2     # OpenGL ES 2.0 dipanggil langsung
DEFINES += NPSX_EGL              # konteks EGL sendiri (QGLWidget tidak mengaktifkan konteksnya di Symbian)
symbian: LIBS += -llibEGL
TARGET = NPSX
TEMPLATE = app
VERSION = 0.1.0

symbian {
    TARGET.UID3 = 0xE6A7C921            # ganti dgn UID dev/self-signed
    TARGET.CAPABILITY += UserEnvironment
    TARGET.EPOCHEAPSIZE = 0x400000 0x10000000
    TARGET.EPOCSTACKSIZE = 0x100000   # dynarec: compile_state (~64 KB) + pass* ada di stack
    DEFINES += SYMBIAN_BUILD

    # Optimasi spesifik arsitektur ARM1176JZF-S + hardware VFP Nokia E6
    QMAKE_CFLAGS_RELEASE += -O3 -march=armv6k -mtune=arm1176jzf-s -mfloat-abi=softfp -mfpu=vfp -ffast-math -fomit-frame-pointer
    QMAKE_CXXFLAGS_RELEASE += -O3 -march=armv6k -mtune=arm1176jzf-s -mfloat-abi=softfp -mfpu=vfp -ffast-math -fomit-frame-pointer

    # Static lib core hasil build patch symbian-platform
    MMP_RULES += "STATICLIBRARY pcsx_rearmed_libretro_symbian.lib"
    LIBS += -lhal -llibc -llibm -lmediaclientaudiostream -lws32 -lcone
    INCLUDEPATH += $$MW_LAYER_SYSTEMINCLUDE
    INCLUDEPATH += $$PWD/core/include
    ICON = icon.svg
    DEPLOYMENT.display_name = NPSX
    vendorinfo = "%{\"NRetro\"}" ":\"NRetro\""
    npsx_deployment.pkg_prerules += vendorinfo
    DEPLOYMENT += npsx_deployment
}

SOURCES += src/main.cpp src/core.cpp src/emuwidget.cpp src/coverflow.cpp src/library.cpp src/unwind_stubs.cpp src/filters.cpp src/symbian_jit.cpp src/symbian_audio.cpp src/prof.cpp
HEADERS += src/filters.h src/core.h src/emuwidget.h src/coverflow.h src/library.h src/prof.h
