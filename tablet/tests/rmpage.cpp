#include "../src/rmpage.h"
#include <QGuiApplication>
#include <cassert>
#include <cstring>
#include <iostream>
// Builds a tiny version 6 page file by hand (no real notebook data) and checks parsing and drawing.
static void u8(QByteArray &b,uint v){b.append(char(v));}
static void u32(QByteArray &b,quint32 v){for(int i=0;i<4;++i)b.append(char((v>>(8*i))&0xFF));}
static void f32(QByteArray &b,float f){quint32 v;std::memcpy(&v,&f,4);u32(b,v);}
static void tag(QByteArray &b,uint index,uint type){b.append(char((index<<4)|type));}
static void id(QByteArray &b,uint index,uint a,uint c){tag(b,index,0xF);u8(b,a);u8(b,c);}
static QByteArray lineBlock(int tool,int color,const std::vector<QPointF> &pts,uint version) {
    QByteArray value;u8(value,0x03);
    tag(value,1,4);u32(value,tool);tag(value,2,4);u32(value,color);
    tag(value,3,8);for(int i=0;i<8;++i)u8(value,0);
    tag(value,4,4);f32(value,0);
    QByteArray points;
    for(auto p:pts){f32(points,float(p.x()));f32(points,float(p.y()));
        if(version>=2){u8(points,10);u8(points,0);u8(points,12);u8(points,0);u8(points,1);u8(points,100);}
        else for(int i=0;i<4;++i)f32(points,1);}
    tag(value,5,0xC);u32(value,points.size());value+=points;
    id(value,6,1,1);
    QByteArray body;id(body,1,0,1);id(body,2,2,10);id(body,3,0,0);id(body,4,0,0);tag(body,5,4);u32(body,0);
    tag(body,6,0xC);u32(body,value.size());body+=value;
    QByteArray block;u32(block,body.size());u8(block,0);u8(block,version);u8(block,version);u8(block,5);block+=body;
    return block;
}
int main(int argc,char **argv){
    QGuiApplication app(argc,argv);
    const QByteArray header("reMarkable .lines file, version=6          ");
    // Two strokes; the second one lies far to the right and far below the usual 1404x1872 page.
    QByteArray file=header;
    file+=lineBlock(17,0,{{-300,200},{-100,220},{0,260}},2);
    // an unknown block must be skipped
    {QByteArray junk;u32(junk,3);u8(junk,0);u8(junk,1);u8(junk,1);u8(junk,0x77);junk.append("abc");file+=junk;}
    file+=lineBlock(15,6,{{900,2500},{950,2550}},2);
    file+=lineBlock(6,0,{{0,0},{10,10}},2); // eraser: parsed but never drawn
    file+=lineBlock(17,0,{{10,10},{20,20}},1); // version 1 points
    std::vector<DiaryRmStroke> strokes;
    assert(diaryRmStrokes(file,strokes));
    assert(strokes.size()==4);
    assert(strokes[0].tool==17&&strokes[0].color==0&&strokes[0].points.size()==3);
    assert(strokes[0].points[1]==QPointF(-100,220));
    assert(strokes[1].color==6&&strokes[1].points[1]==QPointF(950,2550));
    assert(strokes[3].points.size()==2);
    // not a page file
    std::vector<DiaryRmStroke> none;assert(!diaryRmStrokes(QByteArray("hello"),none));
    // truncated data never crashes and keeps what was complete
    std::vector<DiaryRmStroke> cut;assert(diaryRmStrokes(file.left(file.size()-20),cut));assert(cut.size()>=2);
    int drawn=0;QImage image=diaryRenderRm(strokes,6000,&drawn);
    assert(drawn==3);assert(!image.isNull());
    // covers x -300..950 and y 10..2550 (scaled by 1620/1404), so it is taller than the 2160 px screen
    assert(image.height()>2160);assert(image.width()>1300);
    // blue stroke is drawn in colour, somewhere near the bottom right
    bool blue=false;for(int y=image.height()-300;y<image.height()&&!blue;++y)for(int x=image.width()-300;x<image.width();++x){QColor c=image.pixelColor(x,y);if(c.blue()>150&&c.red()<100){blue=true;break;}}
    assert(blue);
    // only erased strokes: nothing to draw
    std::vector<DiaryRmStroke> erased{strokes[2]};assert(diaryRenderRm(erased).isNull());
    // tall pages are cut into overlapping parts
    auto parts=diaryRmParts(image);assert(parts.size()>=2);
    int covered=0;for(int i=0;i<parts.size();++i){assert(parts[i].height()<=1900);covered+=parts[i].height();}
    assert(covered>=image.height());
    std::cout<<"rmpage ok\n";
}
