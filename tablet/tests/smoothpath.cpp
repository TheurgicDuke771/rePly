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
 qsizetype before=0,after=0;double worst=0;
 for(const auto &path:letterPaths(out.image)) {
  auto smooth=diarySmoothPath(path);before+=path.size();after+=smooth.size();
  if(path.first()==path.last())assert(smooth.first()==smooth.last());
  else assert(smooth.first()==path.first()&&smooth.last()==path.last());
  // Dots and bullets must stay as traced, or they leave no ink.
  auto box=path.boundingRect();
  if(smooth==path){assert(std::max(box.width(),box.height())<12);continue;}
  for(const auto &p:path){worst=std::max(worst,distance(p,smooth));assert(distance(p,smooth)<=2.0);}
  for(int i=1;i<smooth.size();++i)assert(QLineF(smooth[i-1],smooth[i]).length()<=2.0001);
 }
 assert(after*4<before*3);
 // A pixel-stepped circle comes out round: even points and no sharp turn between them.
 QPolygonF ring;for(int i=0;i<=360;++i){QPointF p(std::lround(30*std::cos(i*0.0174532925)),std::lround(30*std::sin(i*0.0174532925)));if(ring.isEmpty()||ring.last()!=p)ring<<p;}
 auto loop=diarySmoothPath(ring);assert(loop.first()==loop.last()&&loop.size()>85&&loop.size()<105);
 for(int i=1;i<loop.size();++i) {
  double turn=std::abs(QLineF(loop[i-1],loop[i]).angleTo(QLineF(loop[i],loop[i+1<loop.size()?i+1:1])));
  assert(std::min(turn,360-turn)<20);
 }
 QPolygonF straight;for(int i=0;i<=500;++i)straight<<QPointF(i,5);
 auto line=diarySmoothPath(straight,4);assert(line.size()==126&&line.first()==straight.first()&&line.last()==straight.last());
 for(const auto &p:line)assert(p.y()==5);
 assert(diarySmoothPath(QPolygonF()).isEmpty());
 // A bullet's filled spiral keeps its size; a short tail loses its pixel steps.
 QPolygonF spiral;for(int k=0;k<=24;++k){double t=k/24.,a=t*4*3.14159265358979;spiral<<QPointF(std::cos(a),std::sin(a))*4*(1-t);}
 assert(diarySmoothPath(spiral)==spiral);
 QPolygonF tail;for(int i=0;i<9;++i)tail<<QPointF(i/2,i);
 auto even=diarySmoothPath(tail);assert(even!=tail&&even.first()==tail.first()&&even.last()==tail.last());
 std::cout<<"Path smoothing tests passed: "<<before<<" -> "<<after<<" points, moved at most "<<worst<<" px\n";
}
