TEMPLATE = app
TARGET = NPSX

QT += core gui multimedia

INCLUDEPATH += src

SOURCES += src/main.cpp \
           src/core.cpp \
           src/emuwidget.cpp \
           src/coverflow.cpp \
           src/filters.cpp

HEADERS += src/core.h \
           src/emuwidget.h \
           src/coverflow.h \
           src/filters.h

LIBS += $$PWD/pcsx_rearmed_libretro_symbian.a

symbian {
    TARGET.UID3 = 0xE4E50581
    TARGET.CAPABILITY = ReadUserData WriteUserData UserEnvironment
    TARGET.EPOCHEAPSIZE = 0x400000 0x4000000
    TARGET.EPOCSTACKSIZE = 0x14000

    # Sesuaikan nama file ikon SVG jika berbeda di repositori Anda
    # ICON = npsx.svg

    QMAKE_CFLAGS_RELEASE += -O3 -fno-strict-aliasing
    QMAKE_CXXFLAGS_RELEASE += -O3 -fno-strict-aliasing
}
