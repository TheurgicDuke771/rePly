#pragma once
#include <QImage>
#include <QLineF>
#include <QPolygonF>
#include <vector>
#include <algorithm>
#include <cmath>

// Cut `total` pixels into parts of at most `height`, between the text lines listed
// in `lineBoxes` ("top,bottom;...") wherever a line would otherwise be split.
inline std::vector<double> diaryInkCuts(const QString &lineBoxes,double total,double height) {
    std::vector<QPair<double,double>> lines;
    for(auto entry:lineBoxes.split(';',Qt::SkipEmptyParts)) {
        auto pair=entry.split(',');if(pair.size()!=2)continue;
        bool a,b;double top=pair[0].toDouble(&a),bottom=pair[1].toDouble(&b);
        if(a&&b&&std::isfinite(top)&&std::isfinite(bottom)&&bottom>top)lines.push_back({top-3,bottom+3});
    }
    std::vector<double> cuts{0};
    while(cuts.back()+height<total) {
        double start=cuts.back(),cut=start+height;
        // Resolve overlapping line boxes from different table columns.
        bool moved=true;while(moved){moved=false;for(auto line:lines)if(line.first<cut&&line.second>cut&&line.first>start+1){cut=line.first;moved=true;}}
        if(cut<=start+1)cut=start+height;
        cuts.push_back(cut);
    }
    cuts.push_back(total);return cuts;
}
inline std::vector<double> diaryInkCuts(const QImage &image,double height=1200) {
    return diaryInkCuts(image.text("reply-lines"),image.height(),height);
}

// Clip already-traced pen paths, so table rules crossing a section boundary
// continue at exactly the same page coordinate after scrolling.
inline std::vector<QPolygonF> diaryInkBand(const std::vector<QPolygonF> &paths,double top,double bottom) {
    std::vector<QPolygonF> out;
    for(const auto &path:paths) {
        QPolygonF part;
        auto flush=[&]{if(!part.empty()){out.push_back(part);part.clear();}};
        for(int i=1;i<path.size();++i) {
            QPointF a=path[i-1],b=path[i];double dy=b.y()-a.y(),lo=0,hi=1;
            if(std::abs(dy)<1e-9){if(a.y()<top||a.y()>=bottom){flush();continue;}}
            else {double t=(top-a.y())/dy,u=(bottom-a.y())/dy;if(t>u)std::swap(t,u);lo=std::max(lo,t);hi=std::min(hi,u);if(lo>=hi){flush();continue;}}
            QPointF first=a+(b-a)*lo,last=a+(b-a)*hi;
            if(!part.empty()&&QLineF(part.last(),first).length()>0.001)flush();
            if(part.empty())part<<first;
            part<<last;
            if(hi<1)flush();
        }
        flush();
    }return out;
}

// drawLetterPaths refuses more than 3000 strokes or 150000 points in one call.
// A small answer font fits several times that into one 1200 px section, so a
// section is drawn in batches below both limits, in the original stroke order.
inline std::vector<std::vector<QPolygonF>> diaryInkBatches(const std::vector<QPolygonF> &paths,
                                                           size_t maxPaths=2000,size_t maxPoints=100000) {
    std::vector<std::vector<QPolygonF>> out;size_t points=0;
    for(const auto &path:paths) {
        size_t n=size_t(path.size());
        if(out.empty()||out.back().size()>=maxPaths||(!out.back().empty()&&points+n>maxPoints)){out.emplace_back();points=0;}
        out.back().push_back(path);points+=n;
    }
    return out;
}
