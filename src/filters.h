#pragma once
#include <QImage>
#include <QtGlobal>
#include <stddef.h>

enum VideoFilter {
    VF_NONE = 0,
    VF_NEAREST,
    VF_SCALE2X,
    VF_SCALE3X,
    VF_HQ2X,
    VF_HQ4X,
    VF_XBRZ2X,
    VF_XBRZ3X,
    VF_SUPER2XSAI,
    VF_FXAA,
    VF_SCANLINES,
    VF_VIVID,
    VF_COUNT
};

const char* videoFilterName(int filter);
void applyVideoFilter(const quint16* src, unsigned w, unsigned h, size_t pitch, int filter, QImage& dst);
