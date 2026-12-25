#pragma once
#include "log.h"
#include "inkpagination.h"
#include <QAbstractTextDocumentLayout>
#include <QFontMetricsF>
#include <algorithm>
#include <QImage>
#include <QPainter>
#include <QTextBlock>
#include <QTextCursor>
#include <QTextDocument>
#include <QTextTable>
#include <QTextLayout>
#include <QTextList>
#include <QUrl>
#include <QRegularExpression>
#include <cmath>
#include <functional>
#include <stdexcept>

// Markdown is content, never a request to read local files or fetch resources.
class DiaryMarkdownDocument : public QTextDocument {
protected:
    QVariant loadResource(int, const QUrl &) override { return QVariant(); }
};
// Empty task items need content for Qt's Markdown parser to retain the marker.
// A zero-width space reserves a normal-height blank line without a visible label.
inline QString diaryBlankChecklistMarkdown(const QString &text) {
    QStringList lines=text.split('\n');QChar fence;int fenceSize=0;
    static const QRegularExpression fenceLine(R"(^ {0,3}(`{3,}|~{3,})(.*)$)");
    static const QRegularExpression task(R"(^([ ]{0,3}(?:[-+*]|[0-9]+[.)]) +\[[ xX]\])[ \t]*$)");
    static const QRegularExpression bare(R"(^[ ]{0,3}(\[[ xX]\]|☐|□|☑|☒)[ \t]*$)");
    for(QString &line:lines) {
        QString clean=line; if(clean.endsWith('\r'))clean.chop(1);
        auto f=fenceLine.match(clean);
        if(!fence.isNull()) {
            if(f.hasMatch()&&f.captured(1).front()==fence&&f.captured(1).size()>=fenceSize&&f.captured(2).trimmed().isEmpty())fence=QChar();
            continue;
        }
        if(f.hasMatch()){fence=f.captured(1).front();fenceSize=f.captured(1).size();continue;}
        auto t=task.match(clean);
        if(t.hasMatch()){line=t.captured(1)+" \u200b";continue;}
        auto b=bare.match(clean);
        if(b.hasMatch()){
            QString mark=b.captured(1);bool checked=mark.contains('x',Qt::CaseInsensitive)||mark=="☑"||mark=="☒";
            line=QString(checked?"- [x] ":"- [ ] ")+"\u200b";
        }
    }
    return lines.join('\n');
}
// `sections` stacked top to bottom are the whole answer; `image` is the first one.
struct DiaryMarkdownImage { QImage image; QString html; QVector<QImage> sections; };
constexpr int diarySectionPx=8000;      // tallest single image
constexpr int diaryMaxAnswerPx=32000;   // about 15 screens
// Body text height in pixels; headings scale from it.
constexpr int diaryBodyPx=38;
inline DiaryMarkdownImage renderDiaryMarkdown(const QString &text, const QString &family,
                                              int width, const QString &footer=QString(), const QStringList &sourceUrls={}, int cellLines=1,
                                              int sectionHeight=diarySectionPx) {
    if(text.size()>64000 || width<300 || width>1600 || cellLines<1 || cellLines>10)
        throw std::runtime_error("Markdown answer exceeds size limit");
    DiaryMarkdownDocument doc;
    // Kalam Light at about 12 pt on the Paper Pro (229 ppi). No bold anywhere: the answer
    // font ships one weight, and a synthesized bold fills small letters before thinning.
    QFont body(family); body.setPixelSize(diaryBodyPx); body.setWeight(QFont::Light); body.setWordSpacing(3);
    doc.setDefaultFont(body); doc.setDocumentMargin(16); doc.setIndentWidth(60);
    QTextOption option; option.setWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);
    doc.setDefaultTextOption(option);
    doc.setMarkdown(diaryBlankChecklistMarkdown(text),QTextDocument::MarkdownFeatures(QTextDocument::MarkdownDialectGitHub)|QTextDocument::MarkdownNoHTML);
    // Replace image objects with explicit descriptions. No broken-image icons or
    // implicit network access; generated function plots have their own renderer.
    QVector<QPair<int,QTextImageFormat>> images;
    for(auto b=doc.begin();b.isValid();b=b.next())
        for(auto it=b.begin();!it.atEnd();++it) {
            auto f=it.fragment();
            if(f.charFormat().isImageFormat()) images.append({f.position(),f.charFormat().toImageFormat()});
        }
    for(auto it=images.crbegin();it!=images.crend();++it) {
        QTextCursor c(&doc);c.setPosition(it->first);c.movePosition(QTextCursor::NextCharacter,QTextCursor::KeepAnchor);
        QString alt=it->second.stringProperty(QTextFormat::ImageAltText);
        c.insertText("[Image: "+(alt.isEmpty()?QString("external image"):alt)+"]",QTextCharFormat());
    }
    for(auto b=doc.begin();b.isValid();b=b.next()) {
        QTextCursor c(b); auto bf=b.blockFormat();
        bool code=bf.hasProperty(QTextFormat::BlockCodeFence)||bf.hasProperty(QTextFormat::BlockCodeLanguage);
        bool table=c.currentTable()!=nullptr;
        bf.setNonBreakableLines(false);bf.setTopMargin(12);bf.setBottomMargin(18);
        bf.setLineHeight(125, QTextBlockFormat::ProportionalHeight);
        if(bf.intProperty(QTextFormat::BlockQuoteLevel)>0) bf.setLeftMargin(36*bf.intProperty(QTextFormat::BlockQuoteLevel));
        c.setBlockFormat(bf);
        c.select(QTextCursor::BlockUnderCursor);
        QTextCharFormat format;format.setForeground(Qt::black);
        if(table||code){format.setFontFamilies({code?"DejaVu Sans Mono":"DejaVu Sans"});format.setProperty(QTextFormat::FontPixelSize,34);}
        if(code){format.setBackground(QColor(235,235,235));}
        int level=bf.headingLevel();
        if(level){format.setProperty(QTextFormat::FontPixelSize, qMax(diaryBodyPx,int(std::lround((84-level*4)*diaryBodyPx/60.0))));format.setFontWeight(QFont::Light);}
        c.mergeCharFormat(format);
        for(auto it=b.begin();!it.atEnd();++it) {
            auto f=it.fragment();auto cf=f.charFormat();QTextCharFormat change;
            if(cf.hasProperty(QTextFormat::FontWeight)&&cf.fontWeight()>QFont::Light&&!cf.fontFixedPitch())change.setFontWeight(QFont::Light);
            if(cf.fontFixedPitch()){change.setFontFamilies({"DejaVu Sans Mono"});change.setProperty(QTextFormat::FontPixelSize,34);change.setBackground(QColor(235,235,235));}
            if(cf.isAnchor()) {
                QString scheme=QUrl(cf.anchorHref()).scheme().toLower();
                if(scheme!="https"&&scheme!="http"&&scheme!="mailto") {change.setAnchor(false);change.setAnchorHref(QString());}
                change.setForeground(Qt::black);change.setFontUnderline(true);
            }
            QTextCursor span(&doc);span.setPosition(f.position());span.setPosition(f.position()+f.length(),QTextCursor::KeepAnchor);span.mergeCharFormat(change);
        }
    }
    // Equal, bounded column widths prevent long cells from widening the image.
    std::function<void(QTextFrame*)> tables=[&](QTextFrame *frame){
        for(auto child:frame->childFrames()) {
            if(auto table=dynamic_cast<QTextTable*>(child)) {
                if(table->columns()>12) throw std::runtime_error("Table too wide; ask for fewer columns");
                auto tf=table->format();tf.setWidth(QTextLength(QTextLength::PercentageLength,100));
                tf.setBorderCollapse(true);tf.setBorder(3);tf.setBorderStyle(QTextFrameFormat::BorderStyle_Solid);tf.setCellPadding(12);tf.setCellSpacing(0);
                QList<QTextLength> cols;for(int i=0;i<table->columns();++i)cols.append(QTextLength(QTextLength::PercentageLength,100.0/table->columns()));
                tf.setColumnWidthConstraints(cols);table->setFormat(tf);
                for(int r=0;r<table->rows();++r)for(int col=0;col<table->columns();++col){
                    auto cell=table->cellAt(r,col);auto cf=cell.format().toTableCellFormat();
                    if(r>0 && cellLines>1)cf.setBottomPadding(8+(cellLines-1)*60);
                    cf.setBorder(3);cf.setBorderStyle(QTextFrameFormat::BorderStyle_Solid);cf.setBorderBrush(Qt::black);cell.setFormat(cf);
                }
            }
            tables(child);
        }
    };tables(doc.rootFrame());
    if(!footer.isEmpty()) {
        QTextCursor c(&doc);c.movePosition(QTextCursor::End);c.insertBlock(QTextBlockFormat(),QTextCharFormat());
        QTextCharFormat small;small.setFontFamilies({"DejaVu Sans"});small.setProperty(QTextFormat::FontPixelSize,23);small.setForeground(Qt::black);
        c.insertText("\n"+footer,small);
    }
    for(int i=0;i<sourceUrls.size();++i) {
        const QString url=sourceUrls[i];
        if(QUrl(url).scheme()!="https"&&QUrl(url).scheme()!="http")continue;
        for(const QString &needle:QStringList{QString("[%1]").arg(i+1),url}) {
            QTextCursor found(&doc);
            while(!(found=doc.find(needle,found)).isNull()) {
                QTextCharFormat link;link.setAnchor(true);link.setAnchorHref(url);link.setForeground(Qt::black);link.setFontUnderline(true);found.mergeCharFormat(link);
            }
        }
    }
    doc.setTextWidth(width);
    QSizeF size=doc.documentLayout()->documentSize();
    if(size.width()>width+1 || !std::isfinite(size.height()) || size.height()>diaryMaxAnswerPx) {
        replyWarning("[reply] Answer layout %.0f x %.0f px exceeds %d x %d px (%d characters)",size.width(),size.height(),width,diaryMaxAnswerPx,int(doc.characterCount()));
        throw std::runtime_error("Formatted answer too large; ask for a shorter answer or narrower table");
    }
    // Preserve real line geometry for live-ink stroke ordering (not pixel bands).
    QStringList inkLines;
    for(auto b=doc.begin();b.isValid();b=b.next())if(b.layout()) {
        const QRectF bounds=doc.documentLayout()->blockBoundingRect(b);
        for(int i=0;i<b.layout()->lineCount();++i) {
            const auto line=b.layout()->lineAt(i);
            const double top=bounds.top()+line.y();
            inkLines.append(QString::number(top,'f',3)+","+QString::number(top+line.height(),'f',3));
        }
    }
    const int total=qMax(1,int(std::ceil(size.height())));
    // One tall image would need too much memory on the tablet, so a long answer is
    // painted in sections that fit together exactly and are cut between lines.
    const auto cuts=diaryInkCuts(inkLines.join(';'),total,sectionHeight);
    DiaryMarkdownImage out;out.html=doc.toHtml();
    for(size_t section=1;section<cuts.size();++section) {
        const int from=int(cuts[section-1]),to=int(cuts[section]);if(to<=from)continue;
        QImage image(width,to-from,QImage::Format_ARGB32_Premultiplied);
        if(image.isNull())throw std::runtime_error("Cannot allocate formatted answer image");
        image.fill(Qt::transparent);QPainter p(&image);p.setRenderHint(QPainter::Antialiasing);
        p.translate(0,-from);
        QAbstractTextDocumentLayout::PaintContext context;context.palette.setColor(QPalette::Text,Qt::black);
        context.clip=QRectF(0,from,width,to-from);
        doc.documentLayout()->draw(&p,context);
        p.setPen(QPen(Qt::black,3));
        for(auto b=doc.begin();b.isValid();b=b.next())if(b.blockFormat().intProperty(QTextFormat::BlockQuoteLevel)>0){
            QRectF r=doc.documentLayout()->blockBoundingRect(b);p.drawLine(QPointF(r.left()-12,r.top()),QPointF(r.left()-12,r.bottom()));
        }
        for(auto b=doc.begin();b.isValid();b=b.next()) {
            if(b.blockFormat().hasProperty(QTextFormat::BlockTrailingHorizontalRulerWidth)) {
                auto r=doc.documentLayout()->blockBoundingRect(b);p.setPen(QPen(Qt::black,3));
                p.drawLine(QPointF(r.left(),r.center().y()),QPointF(r.right(),r.center().y()));
            }
            auto marker=b.blockFormat().marker();
            if(b.textList()&&marker==QTextBlockFormat::MarkerType::NoMarker&&b.layout()&&b.layout()->lineCount()) {
                // Qt's bullet is a disc a few pixels wide; with a small answer font it thins
                // to a speck that writes no ink. Draw bullets sized from the body font.
                const auto style=b.textList()->format().style();
                if(style==QTextListFormat::ListDisc||style==QTextListFormat::ListCircle||style==QTextListFormat::ListSquare) {
                    auto line=b.layout()->lineAt(0);auto bounds=doc.documentLayout()->blockBoundingRect(b);
                    const qreal textX=bounds.left()+line.x(),top=bounds.top()+line.y();
                    const QFontMetricsF metrics(doc.defaultFont());
                    const qreal r=std::clamp(metrics.xHeight()*0.22,3.0,8.0);
                    const QPointF centre(textX-24-r,top+line.ascent()-metrics.xHeight()/2);
                    p.save();p.setCompositionMode(QPainter::CompositionMode_Clear);
                    p.fillRect(QRectF(textX-75,top-2,71,line.height()+4),Qt::transparent);p.restore();
                    p.save();p.setRenderHint(QPainter::Antialiasing);
                    if(style==QTextListFormat::ListCircle){p.setPen(QPen(Qt::black,2));p.setBrush(Qt::NoBrush);p.drawEllipse(centre,r,r);}
                    else {p.setPen(Qt::NoPen);p.setBrush(Qt::black);
                        if(style==QTextListFormat::ListSquare)p.drawRect(QRectF(centre-QPointF(r*0.8,r*0.8),QSizeF(r*1.6,r*1.6)));
                        else p.drawEllipse(centre,r,r);}
                    p.restore();
                }
                continue;
            }
            if(!b.textList()||marker==QTextBlockFormat::MarkerType::NoMarker||!b.layout()||!b.layout()->lineCount())continue;
            auto line=b.layout()->lineAt(0);auto bounds=doc.documentLayout()->blockBoundingRect(b);
            qreal textX=bounds.left()+line.x();qreal top=bounds.top()+line.y();
            // Replace Qt's hairline task marker, retaining list indentation and labels.
            p.save();p.setCompositionMode(QPainter::CompositionMode_Clear);
            p.fillRect(QRectF(textX-75,bounds.top()-2,71,bounds.height()+4),Qt::transparent);p.restore();
            QRectF box(textX-44,top+(line.height()-36)/2,36,36);
            p.setPen(QPen(Qt::black,3));p.setBrush(Qt::NoBrush);p.drawRect(box);
            if(marker==QTextBlockFormat::MarkerType::Checked){p.drawLine(box.topLeft()+QPointF(6,6),box.bottomRight()-QPointF(6,6));p.drawLine(box.topRight()+QPointF(-6,6),box.bottomLeft()+QPointF(6,-6));}
        }
        p.end();
        QStringList sectionLines;
        for(const auto &entry:inkLines) {
            const double top=entry.section(',',0,0).toDouble(),bottom=entry.section(',',1,1).toDouble();
            if(bottom>from&&top<to)sectionLines.append(QString::number(top-from,'f',3)+","+QString::number(bottom-from,'f',3));
        }
        image.setText("reply-lines",sectionLines.join(';'));
        out.sections.append(image);
    }
    out.image=out.sections.first();
    return out;
}
