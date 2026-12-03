#pragma once
#include <QImage>
#include <cstdlib>

// Do two captures of the same page show the same ink?
//
// Colour e-ink (Paper Pro) draws fresh strokes darker and lets them settle to
// their final colour a few seconds later, so an exact pixel comparison reports
// a false "page changed". Compare where ink is instead of what colour it is:
// per 8x8 cell, the share of dark pixels must agree. A new or moved stroke
// still changes several cells; a few cells of edge noise are tolerated.
inline bool diarySameInk(const QImage &a,const QImage &b) {
    if(a.isNull()||a.size()!=b.size())return false;
    const QImage ga=a.convertToFormat(QImage::Format_Grayscale8),gb=b.convertToFormat(QImage::Format_Grayscale8);
    constexpr int cell=8,dark=128,tolerated=2;
    int mismatched=0;
    for(int top=0;top<ga.height();top+=cell)for(int left=0;left<ga.width();left+=cell) {
        int inkA=0,inkB=0,total=0;
        for(int y=top;y<qMin(top+cell,ga.height());++y) {
            const uchar *ra=ga.constScanLine(y),*rb=gb.constScanLine(y);
            for(int x=left;x<qMin(left+cell,ga.width());++x){inkA+=ra[x]<dark;inkB+=rb[x]<dark;++total;}
        }
        if(std::abs(inkA-inkB)*10>total*3 && ++mismatched>tolerated)return false;
    }
    return true;
}
