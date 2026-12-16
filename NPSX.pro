TEMPLATE = app
TARGET = NPSX

QT += core gui multimedia

INCLUDEPATH += src
exists(core): INCLUDEPATH += core
exists(core/frontend/libretro): INCLUDEPATH += core/frontend/libretro
exists(core/include): INCLUDEPATH += core/include

SOURCES += src/main.cpp \
           src/core.cpp \
           src/emuwidget.cpp \
           src/coverflow.cpp \
           src/filters.cpp

HEADERS += src/core.h \
           src/emuwidget.h \
           src/coverflow.h \
           src/filters.h

exists(src/library.cpp): SOURCES += src/library.cpp
exists(src/library.h): HEADERS += src/library.h

symbian {
    TARGET.UID3 = 0xE4E50581
    TARGET.CAPABILITY = ReadUserData WriteUserData UserEnvironment
    TARGET.EPOCHEAPSIZE = 0x400000 0x4000000
    TARGET.EPOCSTACKSIZE = 0x14000

    ICON = icon.svg
    LIBS += -lpcsx_rearmed_libretro_symbian
    MMP_RULES += "OPTION GCCE -O3 -fno-strict-aliasing"
}
