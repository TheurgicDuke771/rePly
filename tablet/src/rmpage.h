#pragma once
// Reads a reMarkable notebook page file (.rm, format version 6) and draws every pen stroke on it.
// This is how the page reader sees a whole page, including writing that is outside the screen at the
// current zoom or scroll position. Nothing here touches the screen or the notebook view.
// Not drawn: typed text, highlighted text, imported PDF backgrounds, page templates.
#include <QByteArray>
#include <QColor>
#include <QImage>
#include <QList>
#include <QPainter>
#include <QPainterPath>
#include <QPointF>
#include <QtGlobal>
#include <cstring>
#include <vector>

struct DiaryRmStroke {int tool=0;int color=0;QList<QPointF> points;};

namespace diary_rm {
// Bounds-checked little-endian reader over one block.
struct Cursor {
    const uchar *p;qsizetype n;qsizetype pos=0;bool ok=true;
    bool need(qsizetype k){if(!ok||k<0||pos+k>n){ok=false;return false;}return true;}
    uint u8(){if(!need(1))return 0;return p[pos++];}
    uint u16(){if(!need(2))return 0;uint v=p[pos]|(p[pos+1]<<8);pos+=2;return v;}
    quint32 u32(){if(!need(4))return 0;quint32 v=quint32(p[pos])|(quint32(p[pos+1])<<8)|(quint32(p[pos+2])<<16)|(quint32(p[pos+3])<<24);pos+=4;return v;}
    float f32(){quint32 v=u32();float f;std::memcpy(&f,&v,4);return f;}
    double f64(){quint64 lo=u32(),hi=u32();quint64 v=lo|(hi<<32);double d;std::memcpy(&d,&v,8);return d;}
    quint64 varuint(){quint64 r=0;int shift=0;for(;;){uint b=u8();if(!ok)return 0;r|=quint64(b&0x7F)<<shift;shift+=7;if(!(b&0x80)||shift>63)break;}return r;}
    // A tag is (index<<4)|type. Returns false and rewinds if it is not the expected one.
    bool tag(uint index,uint type){qsizetype save=pos;quint64 x=varuint();if(ok&&x==((quint64(index)<<4)|type))return true;pos=save;ok=ok&&true;return false;}
    bool peekTag(uint index,uint type){qsizetype save=pos;bool save_ok=ok;quint64 x=varuint();bool match=ok&&x==((quint64(index)<<4)|type);pos=save;ok=save_ok;return match;}
    bool id(uint index){if(!tag(index,0xF))return false;u8();varuint();return ok;}
};
}

// Parses the stroke lines out of an .rm file. Unknown blocks and unknown data are skipped. Returns false
// only when the data is not a version 6 page file at all.
inline bool diaryRmStrokes(const QByteArray &data,std::vector<DiaryRmStroke> &out) {
    static const char header[]="reMarkable .lines file, version=6          ";
    const qsizetype headerSize=sizeof(header)-1;
    if(data.size()<headerSize||std::memcmp(data.constData(),header,headerSize)!=0)return false;
    const uchar *base=reinterpret_cast<const uchar*>(data.constData());
    qsizetype pos=headerSize;
    while(pos+8<=data.size()) {
        diary_rm::Cursor head{base+pos,8};
        const quint32 length=head.u32();head.u8();head.u8();const uint version=head.u8();const uint type=head.u8();
        pos+=8;
        if(qsizetype(length)>data.size()-pos)break;
        if(type==0x05) {
            diary_rm::Cursor c{base+pos,qsizetype(length)};
            // parent, item, left, right ids, deleted length, then the optional value sub-block
            if(c.id(1)&&c.id(2)&&c.id(3)&&c.id(4)&&c.tag(5,0x4)) {
                c.u32();
                if(c.ok&&c.tag(6,0xC)) {
                    const quint32 valueLength=c.u32();const qsizetype valueEnd=c.pos+qsizetype(valueLength);
                    if(c.ok&&valueEnd<=c.n&&c.u8()==0x03) {
                        DiaryRmStroke s;
                        if(c.tag(1,0x4))s.tool=int(c.u32());
                        if(c.tag(2,0x4))s.color=int(c.u32());
                        if(c.tag(3,0x8))c.f64();
                        if(c.tag(4,0x4))c.f32();
                        if(c.ok&&c.tag(5,0xC)) {
                            const quint32 bytes=c.u32();const qsizetype size=version>=2?14:24;
                            if(c.ok&&bytes%size==0&&c.pos+qsizetype(bytes)<=c.n) {
                                const qsizetype count=bytes/size;s.points.reserve(count);
                                for(qsizetype i=0;i<count;++i) {
                                    const float x=c.f32(),y=c.f32();
                                    if(version>=2){c.u16();c.u16();c.u8();c.u8();}else{c.f32();c.f32();c.f32();c.f32();}
                                    s.points.append(QPointF(x,y));
                                }
                                if(c.ok&&s.points.size()>=1)out.push_back(std::move(s));
                            }
                        }
                    }
                }
            }
        }
        pos+=length;
    }
    return true;
}

// Pen tools that remove ink or only shade it are not drawn.
inline bool diaryRmDrawn(int tool) {return tool!=6&&tool!=8&&tool!=23;}
inline bool diaryRmHighlighter(int tool) {return tool==5||tool==18;}
inline QColor diaryRmColor(int color) {
    switch(color) {
    case 1:case 8:return QColor(110,110,110);
    case 2:return QColor(255,255,255);
    case 3:case 13:return QColor(235,200,0);
    case 4:case 10:return QColor(0,140,40);
    case 5:return QColor(225,60,140);
    case 6:return QColor(20,40,220);
    case 7:return QColor(210,20,20);
    case 9:return QColor(235,200,0);
    case 11:return QColor(0,160,190);
    case 12:return QColor(200,0,160);
    default:return QColor(0,0,0);
    }
}

// Draws all strokes on a white image that covers every stroke (plus a margin), at screen scale
// (the page file uses a 1404-wide page, the Paper Pro screen is 1620 wide). Returns a null image when
// nothing is drawn. If the longer side would exceed maxSide the image is scaled down.
inline QImage diaryRenderRm(const std::vector<DiaryRmStroke> &strokes,int maxSide=6000,int *drawn=nullptr) {
    const double scale=1620.0/1404.0;
    double x0=1e30,y0=1e30,x1=-1e30,y1=-1e30;int count=0;
    for(const auto &s:strokes) {
        if(!diaryRmDrawn(s.tool)||s.color==2)continue;
        ++count;
        for(const auto &p:s.points){x0=qMin(x0,p.x());x1=qMax(x1,p.x());y0=qMin(y0,p.y());y1=qMax(y1,p.y());}
    }
    if(drawn)*drawn=count;
    if(count==0)return {};
    const double margin=40;
    x0-=margin;y0-=margin;x1+=margin;y1+=margin;
    double s=scale;const double longSide=qMax(x1-x0,y1-y0)*s;
    if(longSide>maxSide)s*=maxSide/longSide;
    const int w=qMax(200,int((x1-x0)*s)),h=qMax(200,int((y1-y0)*s));
    QImage image(w,h,QImage::Format_RGB888);image.fill(Qt::white);
    QPainter painter(&image);painter.setRenderHint(QPainter::Antialiasing);
    for(const auto &st:strokes) {
        if(!diaryRmDrawn(st.tool)||st.color==2||st.points.isEmpty())continue;
        const bool highlight=diaryRmHighlighter(st.tool);
        QColor color=diaryRmColor(highlight&&st.color==0?3:st.color);
        if(highlight)color.setAlpha(90);
        QPen pen(color,highlight?qMax(8.0,18*s):qMax(2.2,2.6*s),Qt::SolidLine,Qt::RoundCap,Qt::RoundJoin);
        painter.setPen(pen);
        QPainterPath path;
        path.moveTo((st.points[0].x()-x0)*s,(st.points[0].y()-y0)*s);
        if(st.points.size()==1)path.lineTo((st.points[0].x()-x0)*s+0.1,(st.points[0].y()-y0)*s);
        for(qsizetype i=1;i<st.points.size();++i)path.lineTo((st.points[i].x()-x0)*s,(st.points[i].y()-y0)*s);
        painter.drawPath(path);
    }
    painter.end();
    return image;
}

// Splits a tall page image into parts of at most maxHeight pixels that overlap a little, so that no line of
// writing is lost at a cut.
inline QList<QImage> diaryRmParts(const QImage &image,int maxHeight=1900,int overlap=140) {
    QList<QImage> parts;
    if(image.isNull())return parts;
    if(image.height()<=maxHeight){parts.append(image);return parts;}
    for(int top=0;top<image.height();top+=maxHeight-overlap) {
        const int h=qMin(maxHeight,image.height()-top);
        parts.append(image.copy(0,top,image.width(),h));
        if(top+h>=image.height())break;
    }
    return parts;
}
