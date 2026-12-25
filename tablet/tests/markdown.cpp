#include <QGuiApplication>
#include <QFontDatabase>
#include <QFile>
#include <cassert>
#include <iostream>
#include "../src/markdown.h"
#include "../src/letterpaths.h"
int main(int argc,char **argv){
 QGuiApplication app(argc,argv);
 int id=QFontDatabase::addApplicationFont("fonts/Caveat.ttf");assert(id>=0);
 assert(QFontDatabase::addApplicationFont("fonts/DejaVuSansMono.ttf")>=0);
 QString family=QFontDatabase::applicationFontFamilies(id).first();
 QString sample=QString::fromUtf8(R"(# Markdown on your notebook
A **bold idea**, *a little emphasis*, and ~~a correction~~. Inline code: `x = 2`.

## A small comparison
| Feature | Before | Now |
| :--- | :---: | ---: |
| Headings | ## marks | Larger text |
| Tables | Plain text | Aligned cells |
| Code | Handwriting | Monospace |

### Lists and tasks
1. Write a question.
2. Tap the ChatGPT icon.
   - The answer appears below.
   - Scroll down to read more.

- [x] Keep the fast renderer
- [ ] Try another question

> A quote can span multiple lines and still have a clear margin.

```python
# Markdown inside code stays literal: **bold**
for x in range(3):
    print(x * x)
```

---
[OpenAI](https://openai.com) • Escaped \*asterisks\* • café
)");
 auto out=renderDiaryMarkdown(sample,family,1174,"Checked at: 2026-10-20 10:00 AM EDT\nSources\n[1] Example source\nhttps://example.com");
 assert(!out.image.isNull()&&out.image.width()==1174&&out.image.height()>1000);
 assert(out.html.contains("<table")&&out.html.contains("<h1")&&out.html.contains("<ol")&&out.html.contains("DejaVu Sans Mono"));
 assert(out.html.contains("**bold**")&&out.html.contains("href=\"https://openai.com\""));
 QImage preview(out.image.size(),QImage::Format_RGB32);preview.fill(Qt::white);QPainter painter(&preview);painter.drawImage(0,0,out.image);painter.end();assert(preview.save("markdown-preview.png"));
 auto unsafe=renderDiaryMarkdown("![private](file:///etc/passwd)\n\n[bad](javascript:alert)\n\n<script>alert(1)</script>",family,1174);
 assert(!unsafe.html.contains("<img")&&!unsafe.html.contains("href=\"javascript:")&&!unsafe.html.contains("<script"));
 auto wide=renderDiaryMarkdown("```\n"+QString(150,'x')+"\n```\n\n| Long | Short |\n|---|---|\n|"+QString(200,'a')+"|ok|",family,1174);
 assert(wide.image.width()==1174);
 auto cited=renderDiaryMarkdown("A sourced **answer** [1]",family,1174,"[1] Source\nhttps://example.com",{"https://example.com"});
 assert(cited.html.contains("href=\"https://example.com\""));
 // Blank items must remain ten distinct task blocks and ten visible rows.
 for(const QString &item:QStringList{"- [ ]","- [ ] ","☐","[ ]","- [x]"}) {
  QStringList items;for(int i=0;i<10;++i)items.append(item);
  QString input=items.join('\n');DiaryMarkdownDocument tasks;tasks.setMarkdown(diaryBlankChecklistMarkdown(input),QTextDocument::MarkdownDialectGitHub);
  int markers=0;for(auto b=tasks.begin();b.isValid();b=b.next())if(b.blockFormat().marker()!=QTextBlockFormat::MarkerType::NoMarker)++markers;
  assert(markers==10);auto checklist=renderDiaryMarkdown(input,family,1174);assert(checklist.image.height()>500);
  int rows=0;bool previous=false;for(int y=0;y<checklist.image.height();++y){bool ink=false;for(int x=0;x<100;++x){auto px=checklist.image.pixelColor(x,y);if(px.alpha()>100&&px.red()<100){ink=true;break;}}if(ink&&!previous)++rows;previous=ink;}assert(rows==10);
  if(item=="- [ ]") {QImage preview(checklist.image.size(),QImage::Format_RGB32);preview.fill(Qt::white);QPainter p(&preview);p.drawImage(0,0,checklist.image);p.end();assert(preview.save("checklist-preview.png"));}
 }
 for(const QString &literal:QStringList{"```markdown\n- [ ]\n☐\n```","~~~\n- [ ]\n~~~","    - [ ]","- [ ] Existing label","☐ ☐ ☐"})assert(diaryBlankChecklistMarkdown(literal)==literal);
 // A long answer is split into sections instead of being rejected; only extreme lengths fail.
 {auto tall=renderDiaryMarkdown(QString(16001,'x'),family,1174);int total=0;
  for(const auto &part:tall.sections){assert(part.height()<=diarySectionPx);total+=part.height();}
  assert(tall.sections.size()==2&&total>diarySectionPx);}
 bool rejected=false;try{renderDiaryMarkdown(QString(60000,'x'),family,1174);}catch(...){rejected=true;}assert(rejected);
 // Sections stack to exactly the single image (table, code, bullets, quote, tasks), and no cut crosses a line.
 {auto whole=renderDiaryMarkdown(sample,family,1174);assert(whole.sections.size()==1);
  auto split=renderDiaryMarkdown(sample,family,1174,QString(),{},1,700);assert(split.sections.size()>2);
  QImage stacked(whole.image.size(),whole.image.format());stacked.fill(Qt::transparent);int y=0;
  {QPainter p(&stacked);p.setCompositionMode(QPainter::CompositionMode_Source);for(const auto &part:split.sections){p.drawImage(0,y,part);y+=part.height();}}
  assert(y==whole.image.height());
  int different=0;for(int row=0;row<y;++row)for(int x=0;x<1174;++x)if(stacked.pixel(x,row)!=whole.image.pixel(x,row))++different;
  std::cout<<"Section seams: "<<split.sections.size()<<" sections, "<<different<<" different pixels\n";assert(different==0);
  y=0;for(const auto &part:split.sections){y+=part.height();if(y==whole.image.height())break;
   for(auto entry:whole.image.text("reply-lines").split(';'))assert(!(entry.section(',',0,0).toDouble()<y&&entry.section(',',1,1).toDouble()>y));}}
 // Answers use one light weight at diaryBodyPx: no bold headings or **bold** spans.
 {auto plain=renderDiaryMarkdown("## Heading\n\nSome **strong** and *soft* text.",family,1174);
  assert(!plain.html.contains("font-weight:700")&&!plain.html.contains("font-weight:600"));
  assert(plain.html.contains(QString("font-size:%1px").arg(diaryBodyPx)));}
 // List bullets are drawn at a writable size: each traces to a dot of radius >= 3 px.
 {auto list=renderDiaryMarkdown("- one\n- two\n  - nested",family,1174);int dots=0;
  for(const auto &path:letterPaths(list.image)){auto box=path.boundingRect();if(box.width()>=3&&box.width()<=16&&box.height()>=3&&box.height()<=16&&box.right()<70)++dots;}
  assert(dots==2);}
 std::cout<<"Markdown layout and safety checks passed; preview "<<out.image.height()<<" pixels tall\n";
}
