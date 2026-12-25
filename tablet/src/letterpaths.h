#pragma once
#include <QImage>
#include <QPainter>
#include <QPolygonF>
#include <QLineF>
#include <QSet>
#include <vector>
#include <algorithm>
#include <cmath>

// Thin the handwriting glyphs to centre lines, then follow their connected
// strokes. This avoids both scanline filling and double-outlined letters.
inline std::vector<QPolygonF> letterPaths(const QImage &source) {
    // Flatten transparency onto white: transparent pixels often contain black
    // RGB values and must never become a full-page pen stroke.
    QImage image(source.size(),QImage::Format_RGB32);image.fill(Qt::white);
    { QPainter painter(&image);painter.drawImage(0,0,source); }
    const int w=image.width()+2,h=image.height()+2;
    std::vector<unsigned char> ink(w*h,0);
    for(int y=0;y<image.height();++y)
        for(int x=0;x<image.width();++x)
            ink[(y+1)*w+x+1]=qGray(image.pixel(x,y))<170;
    const int offsets[]={-w,-w+1,1,w+1,w,w-1,-1,-w-1};
    // The mark before thinning, so a small filled dot can be redrawn at its own size.
    // Returns the radius of a compact filled blob (bullet, full stop, i-dot) whose
    // whole thinned skeleton lies inside `core`, else 0 (letters, rings, spurs).
    const std::vector<unsigned char> mask=ink;
    auto dotRadius=[&](int start,const QRectF &core) {
        if(start<0||start>=w*h||!mask[start])return 0.0;
        std::vector<int> stack{start};QSet<int> seen{start};int area=0,left=w,right=0,top=h,bottom=0;
        while(!stack.empty()) {
            int i=stack.back();stack.pop_back();++area;
            left=std::min(left,i%w);right=std::max(right,i%w);top=std::min(top,i/w);bottom=std::max(bottom,i/w);
            if(area>600)return 0.0;
            if(ink[i]&&!core.adjusted(-1,-1,1,1).contains(QPointF(i%w-1,i/w-1)))return 0.0;
            for(int k=0;k<8;++k){int j=i+offsets[k];if(j>=0&&j<w*h&&mask[j]&&!seen.contains(j)){seen.insert(j);stack.push_back(j);}}
        }
        const int bw=right-left+1,bh=bottom-top+1;
        if(std::max(bw,bh)>24||std::max(bw,bh)>2*std::min(bw,bh)||area<0.6*bw*bh)return 0.0;
        return std::sqrt(double(area)/3.14159265358979);
    };
    bool changed=true;
    while(changed) {
        changed=false;
        for(int pass=0;pass<2;++pass) {
            std::vector<int> remove;
            for(int y=1;y<h-1;++y) for(int x=1;x<w-1;++x) {
                int i=y*w+x;if(!ink[i])continue;
                int n[8],count=0,transitions=0;
                for(int k=0;k<8;++k){n[k]=ink[i+offsets[k]];count+=n[k];}
                if(count<2 || count>6)continue;
                for(int k=0;k<8;++k)if(!n[k] && n[(k+1)%8])++transitions;
                if(transitions!=1)continue;
                bool blocked=pass==0 ? (n[0]*n[2]*n[4] || n[2]*n[4]*n[6])
                                     : (n[0]*n[2]*n[6] || n[0]*n[4]*n[6]);
                if(!blocked)remove.push_back(i);
            }
            for(int i:remove)ink[i]=0;
            changed=changed || !remove.empty();
        }
    }
    // Thinning can erase a tiny blob (a 2x2 full stop or i-dot) completely. Put one
    // pixel back at the centre of every mark that has no skeleton left.
    {
        std::vector<unsigned char> done(w*h,0);std::vector<int> stack,mark;
        for(int s=0;s<w*h;++s)if(mask[s]&&!done[s]) {
            stack.assign(1,s);done[s]=1;mark.clear();bool kept=false;
            while(!stack.empty()) {
                int i=stack.back();stack.pop_back();mark.push_back(i);kept=kept||ink[i];
                for(int k=0;k<8;++k){int j=i+offsets[k];if(j>=0&&j<w*h&&mask[j]&&!done[j]){done[j]=1;stack.push_back(j);}}
            }
            if(kept)continue;
            double x=0,y=0;for(int i:mark){x+=i%w;y+=i/w;}
            int centre=int(std::lround(y/mark.size()))*w+int(std::lround(x/mark.size()));
            ink[mask[centre]?centre:mark.front()]=1;
        }
    }
    auto neighbors=[&](int i) {
        std::vector<int> result;
        for(int k=0;k<8;++k) {
            int j=i+offsets[k];if(j<0 || j>=w*h || !ink[j])continue;
            // Avoid a redundant diagonal across an already connected corner.
            if((k%2) && (ink[i+offsets[(k+7)%8]] || ink[i+offsets[(k+1)%8]]))continue;
            result.push_back(j);
        }
        return result;
    };
    auto edge=[](int a,int b)->quint64 {return (quint64(std::min(a,b))<<32)|quint32(std::max(a,b));};
    auto point=[&](int i){return QPointF(i%w-1,i/w-1);};
    QSet<quint64> visited;
    std::vector<QPolygonF> paths;
    auto trace=[&](int start,int next) {
        QPolygonF path;path<<point(start);
        int previous=start,current=next;
        while(true) {
            visited.insert(edge(previous,current));path<<point(current);
            auto ns=neighbors(current);
            if(ns.size()!=2)break;
            int candidate=ns[0]==previous ? ns[1]:ns[0];
            if(visited.contains(edge(current,candidate)))break;
            previous=current;current=candidate;
        }
        paths.push_back(path);
    };
    // Endpoints and junctions first, then closed loops (o, a, e, etc.).
    for(int i=w+1;i<w*(h-1)-1;++i)if(ink[i]) {
        auto ns=neighbors(i);
        if(ns.empty()){QPolygonF dot;dot<<point(i)<<point(i)+QPointF(0.4,0);paths.push_back(dot);}
        if(ns.size()!=2)for(int j:ns)if(!visited.contains(edge(i,j)))trace(i,j);
    }
    for(int i=w+1;i<w*(h-1)-1;++i)if(ink[i])
        for(int j:neighbors(i))if(!visited.contains(edge(i,j)))trace(i,j);
    // A filled mark (list bullet, round full stop) thins to a lone pixel or a
    // one-pixel stub. So small a move leaves no ink on the Paper Pro, so a compact
    // filled mark of radius 1 px or more is drawn as a filled spiral of its size.
    for(auto &path:paths) {
        const QRectF box=path.boundingRect();
        if(box.width()>1.5||box.height()>1.5)continue;
        const QPointF first=path.first();
        const double r=dotRadius((int(std::lround(first.y()))+1)*w+int(std::lround(first.x()))+1,box);
        if(r<1.0)continue;
        const QPointF c=box.center();const double outer=std::max(0.75,r-0.5);QPolygonF spiral;
        for(int k=0;k<=24;++k){double t=k/24.,a=t*4*3.14159265358979;spiral<<c+QPointF(std::cos(a),std::sin(a))*outer*(1-t);}
        path=spiral;
    }
    // Remove one-pixel staircase noise without moving open stroke endpoints.
    for(auto &path:paths)if(path.size()>3) {
        QPolygonF original=path;
        bool closed=original.first()==original.last();
        int count=original.size()-(closed?1:0);
        for(int i=closed?0:1;i<(closed?count:count-1);++i)
            path[i]=(original[(i+count-1)%count]+original[i]*2+original[(i+1)%count])/4;
        if(closed)path.last()=path.first();
    }
    // Prefer the renderer's actual line boxes. A fixed y/60 grid can split
    // one glyph between buckets and draw every letter's top before its bottom.
    std::vector<QPair<double,double>> lines;
    for(const auto &entry:source.text("reply-lines").split(';',Qt::SkipEmptyParts)) {
        const auto pair=entry.split(',');if(pair.size()!=2)continue;
        bool a=false,b=false;double top=pair[0].toDouble(&a),bottom=pair[1].toDouble(&b);
        if(a && b && std::isfinite(top) && std::isfinite(bottom) && bottom>top)lines.push_back({top,bottom});
    }
    // Unannotated images use ink rows separated by real whitespace, never a
    // page-origin-dependent grid. Join small gaps for dots and detached accents.
    if(lines.empty()) {
        int top=-1,last=-1;
        for(int y=0;y<image.height();++y) {
            bool occupied=false;
            for(int x=0;x<image.width() && !occupied;++x)occupied=qGray(image.pixel(x,y))<170;
            if(!occupied)continue;
            if(top<0)top=y;
            else if(y-last>9){lines.push_back({double(top),double(last+1)});top=y;}
            last=y;
        }
        if(top>=0)lines.push_back({double(top),double(last+1)});
    }
    std::sort(lines.begin(),lines.end());
    std::vector<QPair<double,double>> merged;
    for(auto line:lines) {
        if(!merged.empty() && line.first<merged.back().second)merged.back().second=std::max(merged.back().second,line.second);
        else merged.push_back(line);
    }
    auto lineFor=[&](const QRectF &box) {
        int best=0;double distance=1e100,y=box.center().y();
        for(int i=0;i<int(merged.size());++i) {
            double d=std::max({merged[i].first-y,0.0,y-merged[i].second});
            if(d<distance){distance=d;best=i;}
        }
        return best;
    };
    std::stable_sort(paths.begin(),paths.end(),[&](const QPolygonF &a,const QPolygonF &b){
        QRectF x=a.boundingRect(),y=b.boundingRect();
        int lineA=lineFor(x),lineB=lineFor(y);
        return lineA==lineB ? x.left()<y.left() : lineA<lineB;
    });
    return paths;
}

// Traced paths have a point on every pixel, and each point costs a pen report and a
// pause. Smooth away the pixel staircase, then place points evenly, at most `spacing`
// px apart along the curve. Even points keep curves round; dropping the points of a
// nearly straight run (beta2-r1) left visible corners in the letters.
// Dots, bullets and tiny marks are left exactly as traced, and open ends do not move.
inline QPolygonF diarySmoothPath(const QPolygonF &path,double spacing=2.0,int passes=5) {
    if(path.size()<4||spacing<=0)return path;
    const QRectF box=path.boundingRect();
    const double size=std::max(box.width(),box.height());
    // Under 12 px, smooth only a piece that runs from one end to the other (the tail of
    // a g), never a mark that curls up on itself (a bullet's filled spiral).
    const bool runs=QLineF(path.first(),path.last()).length()>0.6*std::hypot(box.width(),box.height());
    if(size<5||(size<12&&!runs))return path;
    QPolygonF smooth=path;
    const bool closed=path.first()==path.last();
    const int count=path.size()-(closed?1:0);
    for(int pass=0;pass<passes;++pass) {
        const QPolygonF from=smooth;
        for(int i=closed?0:1;i<(closed?count:count-1);++i)
            smooth[i]=(from[(i+count-1)%count]+from[i]*2+from[(i+1)%count])/4;
        if(closed)smooth.last()=smooth.first();
    }
    double length=0;
    for(int i=1;i<smooth.size();++i)length+=QLineF(smooth[i-1],smooth[i]).length();
    const int steps=std::max(1,int(std::ceil(length/spacing)));
    QPolygonF out;out<<smooth.first();
    double walked=0;int next=1;
    for(int i=1;i<smooth.size()&&next<steps;++i) {
        const double piece=QLineF(smooth[i-1],smooth[i]).length();
        while(next<steps&&piece>0&&length*next/steps<=walked+piece) {
            out<<smooth[i-1]+(smooth[i]-smooth[i-1])*((length*next/steps-walked)/piece);++next;
        }
        walked+=piece;
    }
    out<<smooth.last();
    return out;
}
