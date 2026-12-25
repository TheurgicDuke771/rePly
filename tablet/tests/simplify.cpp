#include <QFontDatabase>
#include <QGuiApplication>
#include <cassert>
#include <iostream>
#include "../src/letterpaths.h"
#include "../src/markdown.h"
static double distance(const QPointF &p,const QPolygonF &line) {
 double best=1e9;
 for(int i=1;i<line.size();++i){QPointF a=line[i-1],d=line[i]-a,v=p-a;double l=d.x()*d.x()+d.y()*d.y();
  double t=l>0?std::clamp((v.x()*d.x()+v.y()*d.y())/l,0.0,1.0):0;best=std::min(best,std::hypot(v.x()-t*d.x(),v.y()-t*d.y()));}
 return best;
}
int main(int argc,char **argv){
 QGuiApplication app(argc,argv);
 int id=QFontDatabase::addApplicationFont("fonts/Caveat.ttf");assert(id>=0);
 auto out=renderDiaryMarkdown("Sphinx of black quartz, judge my vow: 0123456789 good loops.\n\n- a bullet\n\n| a | b |\n|---|---|\n| 1 | 2 |",
  QFontDatabase::applicationFontFamilies(id).first(),1174);
 qsizetype before=0,after=0;
 for(const auto &path:letterPaths(out.image)) {
  auto simple=diarySimplifyPath(path);before+=path.size();after+=simple.size();
  assert(simple.first()==path.first()&&simple.last()==path.last());
  for(const auto &p:path)assert(distance(p,simple)<=0.3501);
  // Dots and bullets must stay as traced, or they leave no ink.
  auto box=path.boundingRect();if(std::max(box.width(),box.height())<12)assert(simple==path);
 }
 assert(after*2<before);
 QPolygonF ring;for(int i=0;i<=360;++i)ring<<QPointF(30*std::cos(i*0.0174532925),30*std::sin(i*0.0174532925));ring.last()=ring.first();
 auto loop=diarySimplifyPath(ring);assert(loop.size()>8&&loop.size()<60&&loop.first()==loop.last());
 QPolygonF straight;for(int i=0;i<500;++i)straight<<QPointF(i,5);assert(diarySimplifyPath(straight).size()==2);
 assert(diarySimplifyPath(QPolygonF()).isEmpty());
 std::cout<<"Path simplification tests passed: "<<before<<" -> "<<after<<" points\n";
}
