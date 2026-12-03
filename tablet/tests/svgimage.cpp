#include "../src/svgimage.h"
#include "../src/anthropic.h"
#include <QGuiApplication>
#include <cassert>
#include <iostream>
int main(int argc,char **argv){
 QGuiApplication app(argc,argv);
 // Request: Claude gets a drawing prompt with the configured model and effort, no raster call.
 auto p=diarySvgPayload("A cat reading a book",QJsonObject{{"model","claude-haiku-5-5"},{"reasoning_effort","medium"}});
 auto c=tomClaudePayload(p);
 assert(c["model"]=="claude-haiku-5-5");assert(c["system"].toString().contains("ONE complete SVG"));
 assert(c["output_config"].toObject()["effort"]=="medium");assert(c["max_tokens"].toInt()>=24000);
 assert(c["messages"].toArray()[0].toObject()["content"].toArray()[0].toObject()["text"].toString().endsWith("A cat reading a book"));

 // Extraction tolerates code fences and prose around the SVG.
 QString drawing=R"SVG(Here you go:
```svg
<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 1000 1400">
 <rect x="0" y="0" width="1000" height="1400" fill="#fff"/>
 <rect x="40" y="40" width="920" height="620" fill="none" stroke="#000" stroke-width="6"/>
 <circle cx="500" cy="350" r="200" fill="#ddd" stroke="#000" stroke-width="8"/>
 <text x="500" y="1000" font-size="60" font-family="sans-serif" text-anchor="middle">Meow!</text>
</svg>
```)SVG";
 auto root=tomClaudeResponse(QJsonObject{{"stop_reason","end_turn"},{"content",QJsonArray{QJsonObject{{"type","text"},{"text",drawing}}}}});
 QString svg=diarySvgFromResponse(root);assert(svg.startsWith("<svg")&&svg.endsWith("</svg>"));

 // Render: width fixed, height from the viewBox, grayscale, dark ink present.
 QImage img=diaryRenderSvg(svg,1200);
 assert(img.width()==1200&&img.height()==1680&&img.format()==QImage::Format_Grayscale8);
 assert(qGray(img.pixel(600,420))<250);   // shaded circle
 assert(qGray(img.pixel(60,1350))>250);   // white background
 int dark=0;for(int y=0;y<img.height();y+=4)for(int x=0;x<img.width();x+=4)if(qGray(img.pixel(x,y))<80)++dark;assert(dark>200);

 // Sanitizer: scripts, images, foreignObject, styles, event handlers, external refs are removed.
 QString hostile=R"SVG(<svg xmlns="http://www.w3.org/2000/svg" xmlns:xlink="http://www.w3.org/1999/xlink" viewBox="0 0 100 100" onload="evil()">
 <script>evil()</script><style>@import url(http://x/y.css);</style>
 <image href="file:///home/root/.config/reply/config.json" width="100" height="100"/>
 <foreignObject><div xmlns="http://www.w3.org/1999/xhtml">x</div></foreignObject>
 <defs><linearGradient id="g"><stop offset="0" stop-color="#000"/></linearGradient></defs>
 <rect width="10" height="10" fill="url(#g)"/><rect width="10" height="10" fill="url(http://x/y#a)"/>
 <use xlink:href="#g"/><use href="http://x/a.svg#b"/>
 <g><image xlink:href="data:image/png;base64,AA"/><circle r="5"/></g></svg>)SVG";
 QString clean=QString::fromUtf8(diarySanitizeSvg(hostile));
 for(auto bad:{"script","evil","style","image","foreignObject","onload","http://x","file:","data:","@import"})assert(!clean.contains(bad));
 assert(clean.contains("url(#g)")&&clean.contains("href=\"#g\"")&&clean.contains("<circle"));

 bool rejected=false;try{diarySanitizeSvg("<!DOCTYPE svg [<!ENTITY x SYSTEM \"file:///etc/passwd\">]><svg xmlns=\"http://www.w3.org/2000/svg\">&x;</svg>");}catch(...){rejected=true;}assert(rejected);
 rejected=false;try{diarySvgFromResponse(tomClaudeResponse(QJsonObject{{"stop_reason","end_turn"},{"content",QJsonArray{QJsonObject{{"type","text"},{"text","I can't draw that."}}}}}));}catch(...){rejected=true;}assert(rejected);
 rejected=false;try{diaryRenderSvg("<svg xmlns=\"http://www.w3.org/2000/svg\" viewBox=\"0 0 1000 1\"/>",1200);}catch(...){rejected=true;}assert(rejected);
 img.save(argc>1?argv[1]:"/dev/null","PNG");
 std::cout<<"PASS: Claude SVG picture request, extraction, sanitizing (scripts/images/external refs/DTD), grayscale rendering\n";
}
