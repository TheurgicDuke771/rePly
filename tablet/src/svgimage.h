#pragma once
// Picture requests with Claude: Claude cannot generate raster images, so it
// draws the picture as SVG line art, which the tablet sanitizes and renders
// into the same grayscale image path used for generated images.
#include "images.h"
#include <QJsonArray>
#include <QJsonObject>
#include <QPainter>
#include <QRegularExpression>
#include <QSet>
#include <QSvgRenderer>
#include <QXmlStreamReader>
#include <QXmlStreamWriter>
#include <stdexcept>

inline QJsonObject diarySvgPayload(const QString &prompt,const QJsonObject &config) {
    if(prompt.trimmed().isEmpty() || prompt.size()>12000)throw std::runtime_error("Picture prompt is empty or too long");
    return {{"model",config.value("model")},{"max_output_tokens",24000},
        {"reasoning",QJsonObject{{"effort",config.value("reasoning_effort").toString("medium")}}},
        {"instructions",QString(
          "You draw pictures for a black-and-white e-ink paper notebook. Reply with ONE complete SVG document and nothing else: "
          "no prose, no Markdown, no code fences. Start with <svg and end with </svg>.\n"
          "Requirements: xmlns=\"http://www.w3.org/2000/svg\"; viewBox=\"0 0 1000 H\" with H between 600 and 2400 chosen to fit the content; "
          "no width/height attributes. White background (a full-size white rect first). Black strokes, white or gray fills only: "
          "use #000, #fff and grays such as #444, #888, #bbb, #ddd. No color. Stroke widths 3 to 8 for outlines. "
          "Draw clear, recognizable line art with strong outlines and simple shading; avoid tiny details. "
          "Text must be at least 28 units high, in font-family=\"sans-serif\". "
          "Keep every text label clear of lines and of other labels (at least 20 units of space); in charts, stagger or shorten labels instead of letting them touch leader lines. "
          "For comics or manga draw rectangular panels in a clear top-to-bottom reading order with large speech bubbles and the requested dialogue; "
          "follow the requested story and panel count faithfully.\n"
          "Allowed elements only: svg, g, defs, title, desc, path, rect, circle, ellipse, line, polyline, polygon, text, tspan, "
          "linearGradient, radialGradient, stop, clipPath, use. Use presentation attributes, not <style>. "
          "No <image>, <script>, <foreignObject>, <style>, animation, filters, external links or embedded files.")},
        {"input",QJsonArray{QJsonObject{{"role","user"},{"content",QString("Draw this picture:\n")+prompt}}}}};
}

// Take the SVG document out of a model reply (tolerates stray fences/prose).
inline QString diaryExtractSvg(const QString &reply) {
    int start=reply.indexOf("<svg"),end=reply.lastIndexOf("</svg>");
    if(start<0||end<start)throw std::runtime_error("Claude did not return a drawing; please try again");
    return reply.mid(start,end+6-start);
}

// Drawings can be longer than normal answers, so read the text without the
// 64k answer cap and only accept a completed response.
inline QString diarySvgFromResponse(const QJsonObject &root) {
    if(root.value("status").toString()!="completed")throw std::runtime_error("Drawing incomplete; please try again");
    QString text;
    for(auto value:root.value("output").toArray())
        for(auto content:value.toObject().value("content").toArray()) {
            auto item=content.toObject();
            if(item.value("type").toString()=="output_text")text+=item.value("text").toString();
            if(text.size()>600000)throw std::runtime_error("Drawing is too large");
        }
    return diaryExtractSvg(text);
}

// Rebuild the SVG from an allowlist of elements and attributes. Anything that
// could reference outside resources (images, external hrefs, url() to other
// documents, stylesheets, scripts, DTDs/entities) is dropped or rejected.
inline QByteArray diarySanitizeSvg(const QString &svg) {
    if(svg.size()>600000)throw std::runtime_error("Drawing is too large");
    static const QSet<QString> elements{"svg","g","defs","title","desc","path","rect","circle","ellipse","line","polyline","polygon",
        "text","tspan","linearGradient","radialGradient","stop","clipPath","use"};
    static const QSet<QString> attributes{"id","viewBox","preserveAspectRatio","x","y","x1","y1","x2","y2","cx","cy","r","rx","ry",
        "width","height","d","points","transform","fill","fill-opacity","fill-rule","stroke","stroke-width","stroke-opacity",
        "stroke-linecap","stroke-linejoin","stroke-dasharray","stroke-dashoffset","stroke-miterlimit","opacity","font-family",
        "font-size","font-weight","font-style","text-anchor","dominant-baseline","dx","dy","rotate","letter-spacing",
        "offset","stop-color","stop-opacity","gradientUnits","gradientTransform","fx","fy","spreadMethod","clip-path","clipPathUnits",
        "visibility","display","style","href","version"};
    static const QRegularExpression externalUrl(R"(url\(\s*(?!['"]?#))",QRegularExpression::CaseInsensitiveOption);
    QXmlStreamReader in(svg);QByteArray out;QXmlStreamWriter w(&out);
    int skip=0,count=0;bool root=false;
    while(!in.atEnd()) {
        auto token=in.readNext();
        if(token==QXmlStreamReader::DTD||token==QXmlStreamReader::EntityReference)throw std::runtime_error("Drawing contains unsupported markup");
        if(token==QXmlStreamReader::StartElement) {
            if(++count>20000)throw std::runtime_error("Drawing is too complex");
            const QString name=in.name().toString();
            if(skip||!elements.contains(name)||(in.namespaceUri()!=QLatin1String("http://www.w3.org/2000/svg")&&!in.namespaceUri().isEmpty())){++skip;continue;}
            if(!root&&name!="svg")throw std::runtime_error("Invalid drawing");
            w.writeStartElement(name);
            if(!root){w.writeDefaultNamespace("http://www.w3.org/2000/svg");root=true;}
            for(const auto &a:in.attributes()) {
                QString key=a.name().toString(),value=a.value().toString();
                if(!attributes.contains(key))continue; // drops on* handlers, xlink:* other than href, etc.
                if(!a.namespaceUri().isEmpty()&&!(key=="href"&&a.namespaceUri()==QLatin1String("http://www.w3.org/1999/xlink")))continue;
                if(key=="href"&&!value.startsWith('#'))continue;
                if(externalUrl.match(value).hasMatch()||value.contains("@import",Qt::CaseInsensitive)||value.contains("expression(",Qt::CaseInsensitive))continue;
                if(key=="href")w.writeAttribute("http://www.w3.org/1999/xlink","href",value);
                else w.writeAttribute(key,value);
            }
        } else if(token==QXmlStreamReader::EndElement) {
            if(skip){--skip;continue;}
            w.writeEndElement();
        } else if(token==QXmlStreamReader::Characters&&!skip&&root) {
            w.writeCharacters(in.text().toString());
        }
    }
    if(in.hasError()||!root)throw std::runtime_error("Claude returned an invalid drawing; please try again");
    return out;
}

inline QImage diaryRenderSvg(const QString &svg,int width) {
    if(width<300||width>1600)throw std::runtime_error("Invalid drawing width");
    QSvgRenderer renderer(diarySanitizeSvg(svg));
    if(!renderer.isValid())throw std::runtime_error("Claude returned an unreadable drawing; please try again");
    QRectF box=renderer.viewBoxF();
    if(box.isEmpty())box=QRectF(QPointF(0,0),renderer.defaultSize());
    if(box.width()<=0||box.height()<=0)throw std::runtime_error("Drawing has no size");
    int height=qRound(width*box.height()/box.width());
    if(height<50||height>8000)throw std::runtime_error("Drawing proportions are unsupported");
    QImage image(width,height,QImage::Format_RGB32);image.fill(Qt::white);
    {QPainter p(&image);p.setRenderHint(QPainter::Antialiasing);renderer.render(&p,QRectF(0,0,width,height));}
    return diaryGrayscaleImage(image,width);
}
