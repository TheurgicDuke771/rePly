#include "../src/layout.h"
#include <QPainter>
#include <cassert>
#include <iostream>
int main(){
    // A dotted template grid (1x1 black specks every 8 px along rules every 100 px)
    // runs to the bottom of the page; the real writing ends at row 700.
    QImage page(1353,2021,QImage::Format_RGB32);page.fill(Qt::white);
    for(int y=0;y<page.height();++y)for(int x=0;x<page.width();++x)
        if((x%100==0&&y%8==0)||(y%100==0&&x%8==0))page.setPixelColor(x,y,Qt::black);
    {QPainter p(&page);p.setPen(QPen(Qt::black,4,Qt::SolidLine,Qt::RoundCap));
     p.drawLine(200,300,900,300);p.drawLine(250,690,330,700);}
    // The raw search sees the grid: this is the failure the filter exists for.
    assert(lastInkRow(page)>=2000);
    // Without specks only the handwriting remains, down to its last row.
    int last=lastInkRow(diaryWithoutSpecks(page));
    assert(last>=698&&last<=703);
    // Thin-but-real strokes (3 px) survive; a blank page stays blank.
    QImage thin(400,300,QImage::Format_RGB32);thin.fill(Qt::white);
    {QPainter p(&thin);p.setPen(QPen(Qt::black,3));p.drawLine(20,100,300,100);}
    assert(lastInkRow(diaryWithoutSpecks(thin))>=100&&lastInkRow(diaryWithoutSpecks(thin))<=102);
    QImage blank(400,300,QImage::Format_RGB32);blank.fill(Qt::white);
    assert(lastInkRow(diaryWithoutSpecks(blank))==-1);
    assert(diaryWithoutSpecks(QImage()).isNull());
    std::cout<<"specks ok\n";
}
