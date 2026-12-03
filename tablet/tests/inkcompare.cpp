#include "../src/inkcompare.h"
#include <QPainter>
#include <cassert>
#include <iostream>
static QImage page(const QColor &ink,int extraStroke=0) {
    QImage image(400,300,QImage::Format_RGB32);image.fill(Qt::white);
    QPainter p(&image);p.setPen(QPen(ink,4));
    p.drawLine(20,60,300,60);p.drawLine(20,120,200,150);p.drawLine(40,200,120,260);
    if(extraStroke)p.drawLine(200,220,200+extraStroke,220);
    return image;
}
int main(){
    // Identical pages match.
    assert(diarySameInk(page(Qt::blue),page(Qt::blue)));
    // Fresh ink settling from dark navy to final blue is not a page change.
    assert(diarySameInk(page(QColor(0,0,110)),page(QColor(0,0,255))));
    assert(diarySameInk(page(QColor(0,0,60)),page(QColor(30,30,200))));
    // A new stroke, however short, is a change; so is a different page size.
    assert(!diarySameInk(page(Qt::blue),page(Qt::blue,60)));
    assert(!diarySameInk(page(Qt::blue),QImage(401,300,QImage::Format_RGB32)));
    // Ink that disappears is a change.
    QImage blank(400,300,QImage::Format_RGB32);blank.fill(Qt::white);
    assert(!diarySameInk(page(Qt::blue),blank));
    std::cout<<"inkcompare ok\n";
}
