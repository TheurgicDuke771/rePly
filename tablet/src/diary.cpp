#include <algorithm>
#include <QMap>
#include "rmpage.h"
#include <QPointer>
// Ink Diary prototype. GPL-3.0-only. See THIRD_PARTY.md.
#include <atomic>
#include <mutex>
#include <poll.h>
#include <QSaveFile>
#include <thread>
#include <stdexcept>
#include <QBuffer>
#include <QDir>
#include <QEventLoop>
#include <QFontDatabase>
#include <QFontMetrics>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QPointer>
#include <QTemporaryDir>
#include <QUuid>
#include <QMetaMethod>
#include <QMetaProperty>
#include <QTimer>
#include "inserter.inc"
#include "log.h"
#include "layout.h"
#include "response.h"
#include "plot.h"
#include "api.h"
#include "images.h"
#include "svgimage.h"
#include "diagrams.h"
#include "webanswer.h"
#include "markdown.h"
#include "freshness.h"
#include "letterpaths.h"
#include "inkpen.h"
#include "inkpagination.h"
#include "tutor.h"
static bool diaryCancellationRequested();
#include "pathwriter.inc"
#include "feedback.h"
#include "inkcompare.h"
extern "C" char *diary_start(const char *);

namespace {
std::atomic<bool> busy{false}, cancelled{false};
// `cancelled` also stops the work after a page change or a timeout; this one is set only by diary_cancel.
std::atomic<bool> cancelledByUser{false};
QMutex stateMutex;
QString message = "ChatGPT";
QPointer<QObject> originController, originView;
QString originPage;
const QString base = "/home/root/.config/reply";
// Answer handwriting: Kalam Light (SIL OFL 1.1), installed beside the config.
const QString answerFont = base + "/Kalam-Light.ttf";
void state(const QString &text) { QMutexLocker lock(&stateMutex); message = text; }
void require(bool valid, const char *why) { if (!valid) throw std::runtime_error(why); }

// GUI-thread-owned feedback geometry remains fixed throughout a request,
// even while animation frames change or the overlay has already disappeared.
QRect feedbackRect;
void feedbackShow(bool,bool=false) {} // Public edition: no gesture animation.

void logFailure(const char *what,const char *why) {
    if(cancelledByUser)replyInfo("[reply] %s cancelled: %s",what,why);
    else replyError("[reply] %s failed: %s",what,why);
}

#include "autosend.inc"
#include "liveink.inc"

struct DiaryFramebufferConfig { void *address; int width,height,type,bpl; bool reload; };
QImage memoryCapture() {
    if(!framebuffer_spy$getFramebufferConfig || !framebuffer_spy$refreshFramebuffer)return {};
    auto config=((DiaryFramebufferConfig(*)())framebuffer_spy$getFramebufferConfig)();
    if(!config.address || config.width!=1620 || config.height!=2160 || config.type!=2 || config.bpl<6480 || config.bpl>8192)return {};
    ((void(*)())framebuffer_spy$refreshFramebuffer)();
    // RGB32 deliberately ignores the framebuffer's alpha, exactly as rm-shot does.
    return QImage(static_cast<const uchar*>(config.address),1620,2160,config.bpl,QImage::Format_RGB32).convertToFormat(QImage::Format_RGB888);
}
QImage capture(const QString &path, bool forceLegacy=false) {
    require(diaryGuard(), "Cancelled or page changed");

    if(!forceLegacy && QFile::exists(base+"/fast-capture-verified")) {
        auto image=memoryCapture();if(!image.isNull())return image;
    }
    QFile::remove(path);
    QByteArray arg = (path + ",0,0").toUtf8();
    char *result = rm_shot$screenshotHandler(arg.data());
    bool started = result && QByteArray(result) == "success";
    free(result);
    require(started, "Screenshot failed to start");
    // rm-shot writes asynchronously. Decode rather than accepting file existence.
    for (int i=0; i<500; ++i) {
        require(diaryGuard(), "Cancelled or page changed");
        QThread::msleep(20);
        QImage image(path);
        if (!image.isNull()) return image;
    }
    throw std::runtime_error("Screenshot timed out");
}

// Exclude the native toolbar from question pixels and page-change comparisons.
// Its busy icon can update immediately after a fast trigger, without changing ink.
QImage questionPixels(const QImage &screen) {
    const QRect area=diaryCaptureArea();QImage image=screen.copy(area);
    runOnGuiSync([&]{
        // No overlay to mask in the public edition.
        QPainter painter(&image);
        for(auto object:runtimeObjects()) {
            auto item=qobject_cast<QQuickItem*>(object);
            if(!item || !item->isVisible())continue;
            bool ownButton=item->objectName()=="reply-answer-button" || item->objectName()=="reply-auto-button";
            if(!ownButton && item->objectName()!="toolbarLayout")continue;
            if(!ownButton) {
                auto ancestor=item->parentItem();
                while(ancestor && ancestor->metaObject()->indexOfProperty("expanded")<0)ancestor=ancestor->parentItem();
                if(!ancestor || !ancestor->property("expanded").toBool())continue;
            }
            QRectF rect=item->mapRectToScene(QRectF(0,0,item->width(),item->height()));
            painter.fillRect(rect.translated(-area.x(),-area.y()).adjusted(-4,-4,4,4),Qt::white);
        }
    });return image;
}

QJsonObject pageImage(const QImage &image) {
    QByteArray png;QBuffer buffer(&png);buffer.open(QIODevice::WriteOnly);image.save(&buffer,"PNG");
    return {{"type","input_image"},{"detail","high"},{"image_url","data:image/png;base64,"+QString::fromLatin1(png.toBase64())}};
}
void logContext(const char *step,const DiaryTutorSession &tutor) {
    if(!tutor.enabled)replyInfo("[reply] Context for %s: memory is off",step);
    else replyInfo("[reply] Context for %s: %d exchanges, notes on %d pages%s",step,tutor.exchangesKept(),tutor.notePages,tutor.persona?", background":"");
}

QString answer(const QJsonObject &page, const QJsonObject &config, DiaryTutorSession &tutor, const std::function<void(const QString&)> &delta={}) {
    QString key = config.value("api_key").toString().trimmed();
    QString model = config.value("model").toString().trimmed();
    require(!key.isEmpty() && !model.isEmpty(), "Set api_key and model in config.json");
    QString prompt = QString(R"PROMPT(Read the latest unanswered handwritten question. Ignore prior answered questions and the trailing zigzag send gesture. If several questions are still unanswered, transcribe all of them in command and answer every one, in order; if any of them needs kind=search, use it for all and put every question in text. Ask briefly if handwriting is unclear. Reply in the question's language, directly, without repeating the question, introductions, filler or follow-up offers.
Match length to the task: for a simple who/what/where/when factual lookup, return only the requested name, entity, place, date or value, not a sentence restating the question. For example, "Who invented the telephone?" -> "Alexander Graham Bell."; "Capital of France?" -> "Paris."; "3+3?" -> "6". Do not add titles, biographies, background, or an as-of date unless requested or necessary to resolve ambiguity. Definitions may use one concise sentence. Give brief results for trivial arithmetic; complete worked solutions for maths/physics/engineering, including necessary assumptions, method, steps, units and final result. Explain important steps. Do not shorten a solution to fit the screen. Respect requests for only the final answer. Use plain maths, not LaTeX.
For ordinary prose and worked solutions prefer plain paragraphs separated by blank lines, each containing a complete thought or step, so the tablet can start writing before you finish. Use GitHub Markdown when formatting is actually needed. No HTML or external image links. Tables at most five columns. Code fences only for programming code or explicitly requested raw Markdown, never around an entire answer or table.
Return the schema. command transcribes the latest question with context needed for follow-ups. kind=text for ordinary answers, text contains the answer. Empty unused text/expression; default xmin=-5,xmax=5, template={title:"",count:0,labels:[],columns:[],rows:[],cell_lines:1}, calendar={year:2000,month:1,week_start:7}.
kind=search for explicit search/look-up/online verification/source requests OR changing/current facts (news, weather, prices, schedules, officeholders, recent events). text is the standalone contextual query, not an answer. Never answer current facts from training data. Resolve relative dates using the supplied clock; ask if necessary location/date is missing. Timeless questions and fiction need no search. Words like currently, latest or this week about the learner's own work, notes or plans need no search either: answer from the conversation and page notes.
kind=image only for explicit picture/comic/manga generation; text is a faithful detailed standalone image prompt including requested panels, characters and dialogue. Questions about pictures use text. Do not invent unreadable details.
kind=plot only when latest request starts with 'plot' and specifies one real y=f(x). expression uses x, decimal numbers, pi,e,+,-,*,/,^,parentheses,sin,cos,tan,sqrt,abs,exp,ln,log; explicit multiplication, radians and natural log. Use requested xmin/xmax or -5/5. Clarify unsupported/unclear equations instead of changing them.
kind=checklist or table for a requested single template: template.count is exact item/body-row count; labels exactly count entries or [] for blank checklist; columns contains headings, rows exactly count cell arrays or [] for blank body. cell_lines=1..10 controls cell height, not row count; default1. No Markdown in template cells. Defaults:10 checklist items,5 pros/cons rows. For task lists in ordinary Markdown use one '- [ ] label' per line; blank items '- [ ]' individually.
kind=calendar for monthly calendars: calendar.year/month, week_start=7 Sunday default or1 Monday. Resolve relative dates from clock, clarify missing dates. template.cell_lines defaults3. App calculates weekdays and dates; never calculate them yourself.
kind=mermaid for flowcharts/sequence diagrams: text is bare source. Only flowchart TD/graph TD with separate node declarations A["Label"], B("Label"), C{"Decision"} then separate edges A --> B or A -->|Yes| B; max12 nodes/24 edges, decision/edge labels max15 chars. Or sequenceDiagram,2-5 'participant A as Name' declarations and max20 A->>B: Message / B-->>A: Reply lines. No subgraphs, styling, directives, HTML, links, loops, notes or activation. Explain unsupported diagram types with kind=text.
kind=venn: text serialized JSON {"sets":["A","B"],"regions":[{"mask":1,"text":"A only"},{"mask":2,"text":"B only"},{"mask":3,"text":"Both"}]}. 2 or3 sets, include all masks1..3 or1..7 exactly once (1=A,2=B,4=C). Empty text for blank regions. Areas do not represent counts. Labels appear in a numbered legend.
)PROMPT");
    const QString clockContext=diaryCurrentContext(QDateTime::currentDateTimeUtc(),config.value("timezone").toString("UTC"));
    QJsonObject payload{{"model",model},{"reasoning",QJsonObject{{"effort","low"}}},{"store",false},{"max_output_tokens",8192},{"instructions",prompt},
        {"input",QJsonArray{QJsonObject{{"role","user"},{"content",QJsonArray{
            QJsonObject{{"type","input_text"},{"text",clockContext+(tutor.persona ? "Read the latest handwritten contribution and continue this notebook conversation. It may be an answer, drawing, statement or question." : "Read the latest unanswered question on this notebook page.")}},
            page
        }}}}}};
    payload.insert("service_tier",config.value("service_tier").toString("default"));
    payload.insert("text",QJsonObject{{"format",diaryAnswerFormat()}});
    payload.insert("reasoning",QJsonObject{{"effort",config.value("reasoning_effort").toString("medium")}});
    tutor.prepare(payload);logContext("the question",tutor);
    const QString provider=config.value("provider").toString("openai");
    if(provider=="anthropic")payload.insert("instructions",payload.value("instructions").toString()+"\nProvider note: with Claude, kind=image pictures are drawn as black-and-white SVG line art in a second step, so text must be the full standalone picture prompt. Also use kind=image when asked to draw a chart, graph or diagram that kind=plot, mermaid and venn cannot make (for example bar charts, pie charts, labelled sketches); the text then lists the exact data and axes. template.title is a short heading of at most six words; never explain or apologise in it. Re-derive every fact, number and range from your own knowledge instead of copying earlier answers in the conversation, because earlier answers may contain mistakes; when the learner points out a mistake, give the corrected content directly and never mention earlier versions, corrections or what was missing inside tables, cells or text. Ranges in a table must not overlap and must be consistent with each other. Web search (kind=search) and all other supported diagram kinds are available.");
    auto reply=diaryApiRequest(payload,key,diaryGuard,false,delta,provider);
    auto text=responseText(reply);tutor.apiReply=reply;return text;
}

void work() {
    QElapsedTimer timing;timing.start();
    bool completed=false;
    try {
        QTemporaryDir temp("/tmp/reply-XXXXXX");
        require(temp.isValid(), "Cannot create private temporary directory");
        QFile file(base+"/config.json");
        require(file.open(QIODevice::ReadOnly), "Create reply/config.json first");
        QJsonObject config=QJsonDocument::fromJson(file.readAll()).object();
        require(!config.isEmpty(), "Invalid config.json");
        QString notebookId;
        runOnGuiSync([&]{if(auto document=objectProperty(originView,"document"))notebookId=document->property("id").toString();});
        require(!notebookId.isEmpty(),"Cannot identify notebook for agent routing");
        DiaryTutorSession tutor(base,"/home/root/.local/share/reply",notebookId);
        runOnGuiSync([&]{
            for(auto object:runtimeObjects())if(isVisibleObject(object) && controllerProperty(object,"controller")==originController && QString(object->metaObject()->className()).contains("DeviceSceneView")) {
                inkViewportObject=object;inkViewport=diaryInkMapping(object);break;
            }
        });
        require(!inkViewport.isEmpty(),"Cannot establish page viewport");
        state("Reading page...");
        auto screen=capture(temp.path()+"/question.png");
        replyInfo("[reply] Capture ready at %lld ms",timing.elapsed());
        require(screen.size()==diaryCanvasSize(),
                "Paper Pro port requires portrait (1620 x 2160)");
        QSize canvas;
        runOnGuiSync([&] {canvas=activeCanvasSize();});
        require(canvas==screen.size(), "Screen/input coordinates differ; refusing to draw");
        const QRect area=diaryCaptureArea();
        QImage question=questionPixels(screen);
        int last=lastInkRow(diaryWithoutSpecks(question));
        runOnGuiSync([&]{if(!feedbackRect.isEmpty())last=qMax(last,feedbackRect.bottom()-area.y());});
        require(last>=0, "Write a question on a blank page first");
        int top=area.y()+last+45;
        // Native scene images can extend below the current viewport. Render at
        // a fixed readable size, independent of empty space on screen.
        int width=area.width(), available=1825;
        state("Thinking...");
        bool demo=config.value("demo_mode").toBool(false);
        bool pageChecked=false;QString streamRaw,streamedText;int streamHeight=0;
        auto checkPage=[&] {
            if(pageChecked)return;
            state("Checking page...");
            auto current=capture(temp.path()+"/check.png");auto checked=questionPixels(current);
            if(current.size()!=screen.size() || !diarySameInk(checked,question)) {
                question.save("/tmp/reply-question-before.png");checked.save("/tmp/reply-question-after.png");
                throw std::runtime_error("Page changed while thinking; tap the wand again");
            }
            require(diaryGuard(),"Cancelled or page changed");pageChecked=true;
            replyInfo("[reply] Page checked at %lld ms",timing.elapsed());
        };
        auto renderText=[&](const QString &part) {
            DiaryMarkdownImage rendered;QString error;
            runOnGuiSync([&]{try {
                static int font=QFontDatabase::addApplicationFont(answerFont);
                static int mono=QFontDatabase::addApplicationFont(base+"/DejaVuSansMono.ttf");
                require(font>=0&&mono>=0,"Answer fonts missing");
                rendered=renderDiaryMarkdown(part,QFontDatabase::applicationFontFamilies(font).first(),width);
            }catch(const std::exception &e){error=QString::fromUtf8(e.what());}});
            if(!error.isEmpty())throw std::runtime_error(error.toStdString());
            return rendered;
        };
        auto writeChunk=[&](const QString &part) {
            if(part.trimmed().isEmpty())return;
            auto rendered=renderText(part);
            checkPage();require(diaryGuard(),"Cancelled or page changed");
            replyInfo("[reply] Streaming ink starts at %lld ms",timing.elapsed());
            state("Writing black ink... tap stop to cancel");
            for(const auto &section:rendered.sections) {
                auto result=writeLiveInk(section,QPointF(area.x(),top+streamHeight),screen.size());
                if(!result.value("ok").toBool())throw std::runtime_error(result.value("message").toString().toStdString());
                streamHeight+=section.height();
            }
        };
        auto streamDelta=[&](const QString &delta) {
            streamRaw+=delta;require(streamRaw.size()<=64000,"Oversized answer stream");
            auto partial=diaryPartialAnswer(streamRaw);
            if(partial.fields.value("kind")!="text" || !partial.fields.contains("command"))return;
            DiaryAnswer check;check.command=partial.fields.value("command");diaryRequireFreshSearch(check);if(check.search)return;
            // Only immutable, plain paragraphs stream early. Markdown tables,
            // code, references and list layouts wait for their complete content.
            int end=partial.text.lastIndexOf("\n\n");if(end<0)return;end+=2;
            if(end<=streamedText.size())return;
            QString prefix=partial.text.left(end);
            if(prefix.contains(QRegularExpression(R"([`|\[\]#*_<>]|(?m)^\s*(?:[-+>] |[0-9]+[.)] ))")))return;
            if(!prefix.startsWith(streamedText))throw std::runtime_error("Answer prefix changed; partial ink may remain");
            writeChunk(prefix.mid(streamedText.size()).trimmed());streamedText=prefix;
        };
        DiaryAnswer resultAnswer;
        const QJsonObject page=demo?QJsonObject{}:pageImage(question.copy(0,0,question.width(),qMin(question.height(),last+32)));
        if(demo) resultAnswer.text="This is a handwriting test. Live answers will work after you configure an OpenAI API key.";
        else resultAnswer=decodeDiaryAnswer(answer(page,config,tutor,streamDelta));
        if(!demo)diaryRequireFreshSearch(resultAnswer);
        DiaryWebAnswer web;
        if(resultAnswer.search) {
            state("Searching the web...");
            auto searchPayload=diarySearchPayload(resultAnswer.text,config.value("model").toString(),config.value("timezone").toString("UTC"));
            searchPayload.insert("service_tier",config.value("service_tier").toString("default"));
            searchPayload.insert("reasoning",QJsonObject{{"effort",config.value("reasoning_effort").toString("medium")}});
            if(tutor.persona)searchPayload.insert("instructions",searchPayload.value("instructions").toString()+"\nFor this learner, use concise teaching steps, verify resource links before assigning them, and do not claim to have watched a video.\n");
            tutor.prepareFollowUp(searchPayload,page,resultAnswer.command,"Search the web and write the full answer to it. Search request prepared from it:\n"+resultAnswer.text);
            logContext("the web search",tutor);
            web=parseDiarySearch(diaryApiRequest(searchPayload,
                config.value("api_key").toString(),diaryGuard,false,{},config.value("provider").toString("openai")));
            web.checkedAt=diaryLocalClock(QDateTime::currentDateTimeUtc(),config.value("timezone").toString("UTC"));
            resultAnswer.text=web.text;
        }
        replyInfo("[reply] Answer ready at %lld ms",timing.elapsed());
        QString text=resultAnswer.text;
        // Keep citation metadata in the saved HTML, not in the handwritten answer.
        if(resultAnswer.search) {
            for(int i=0;i<web.sources.size();++i)text.replace(QString("[%1]").arg(i+1),QString());
            text=text.trimmed();
        }
        QImage ink; QVector<QImage> sections; QString renderError, renderedHtml;
        bool streamed=!streamedText.isEmpty();
        if(streamed) {
            require(!resultAnswer.search && text.startsWith(streamedText.trimmed()),"Answer changed after streaming; partial ink may remain");
            QString remainder=text.mid(qMin(text.size(),streamedText.size()));
            writeChunk(remainder);
            // The ink is already on the page; this rendering is only the saved copy.
            auto rendered=renderText(text);
            ink=rendered.image;sections=rendered.sections;renderedHtml=rendered.html;
        }
        if(resultAnswer.image) {
            const QString provider=config.value("provider").toString("openai");
            if(provider=="anthropic") {
                // Claude has no raster image model: it draws the picture as SVG line art.
                state("Drawing picture...");
                auto svgPayload=diarySvgPayload(text,config);
                tutor.prepareFollowUp(svgPayload,page,resultAnswer.command,"Draw this picture for it, and reply with the SVG document only:\n"+text);
                logContext("the picture",tutor);
                auto drawing=diaryApiRequest(svgPayload,config.value("api_key").toString(),diaryGuard,false,{},provider,300000);
                ink=diaryRenderSvg(diarySvgFromResponse(drawing),width);
            } else {
                state("Generating grayscale image...");
                ink=diaryDecodeImage(diaryApiRequest(diaryImagePayload(text,config),config.value("api_key").toString(),diaryGuard,true),width);
            }
        }
        runOnGuiSync([&] {
            if(resultAnswer.image || streamed)return;
            if(!resultAnswer.diagram.isEmpty()) {
                try {ink=renderDiaryDiagram(resultAnswer.diagram,text,width);}
                catch(const std::exception &error){renderError=QString::fromUtf8(error.what());}
                return;
            }
            if(resultAnswer.plot) {
                try {ink=renderPlot(resultAnswer,width,available);}
                catch(const std::exception &error){renderError=QString::fromUtf8(error.what());}
                return;
            }
            static int fontId=QFontDatabase::addApplicationFont(answerFont);
            static int monoId=QFontDatabase::addApplicationFont(base+"/DejaVuSansMono.ttf");
            if(monoId<0) {renderError="Code font missing; reinstall Ink Diary";return;}
            if(fontId<0) {renderError="Answer font missing";return;}
            try {
                auto rendered=renderDiaryMarkdown(text,QFontDatabase::applicationFontFamilies(fontId).first(),width,
                    QString(),QStringList(),resultAnswer.cellLines);
                ink=rendered.image;sections=rendered.sections;renderedHtml=resultAnswer.search?diarySourcesHtml(web):rendered.html;
            } catch(const std::exception &error) {renderError=QString::fromUtf8(error.what());}
        });
        if(!renderError.isEmpty()) throw std::runtime_error(renderError.toStdString());
        replyInfo("[reply] Layout ready at %lld ms",timing.elapsed());
        checkPage();
        require(diaryGuard(), "Cancelled or page changed");
        const QString answerDir="/home/root/.local/share/reply/answers";
        require(QDir().mkpath(answerDir), "Cannot create answer image directory");
        QFile::setPermissions(answerDir,QFileDevice::ReadOwner|QFileDevice::WriteOwner|QFileDevice::ExeOwner);
        QString imagePath=answerDir+"/"+QUuid::createUuid().toString(QUuid::WithoutBraces)+".png";
        require(ink.save(imagePath), "Cannot save answer image");
        QFile::setPermissions(imagePath,QFileDevice::ReadOwner|QFileDevice::WriteOwner);
        QStringList extraPaths;
        for(int i=1;i<sections.size();++i) {
            extraPaths.append(imagePath.chopped(4)+QString("-%1.png").arg(i+1));
            require(sections[i].save(extraPaths.last()),"Cannot save answer image");
            QFile::setPermissions(extraPaths.last(),QFileDevice::ReadOwner|QFileDevice::WriteOwner);
        }
        QString htmlPath=imagePath+".html";
        if(!renderedHtml.isEmpty()) {
            QFile html(htmlPath);
            require(html.open(QIODevice::WriteOnly),"Cannot save source links");
            html.setPermissions(QFileDevice::ReadOwner|QFileDevice::WriteOwner);
            QByteArray bytes=renderedHtml.toUtf8();
            require(html.write(bytes)==bytes.size(),"Cannot save source links");
        }
        QString sourcePath=imagePath+(resultAnswer.image || !resultAnswer.diagram.isEmpty() ? ".source.txt" : ".md");
        if(!resultAnswer.plot) {
            QFile raw(sourcePath);
            require(raw.open(QIODevice::WriteOnly),"Cannot save answer Markdown");
            raw.setPermissions(QFileDevice::ReadOwner|QFileDevice::WriteOwner);
            auto bytes=text.toUtf8();require(raw.write(bytes)==bytes.size(),"Cannot save answer Markdown");
        }
        require(diaryGuard(), "Cancelled or page changed");
        QJsonObject result;
        bool live=!resultAnswer.image && resultAnswer.diagram.isEmpty() && !resultAnswer.plot;
        if(streamed) result=QJsonObject{{"ok",true}};
        else if(live) {
            replyInfo("[reply] Writing starts at %lld ms",timing.elapsed());
            state("Writing black ink... tap stop to cancel");
            if(sections.size()>1)replyInfo("[reply] Long answer: writing %d sections",int(sections.size()));
            double sectionTop=top;
            for(const auto &section:sections) {
                result=writeLiveInk(section,QPointF(area.x(),sectionTop),screen.size());
                if(!result.value("ok").toBool())break;
                sectionTop+=section.height();
            }
        } else {
        state("Inserting image...");
        result=insertSceneImage(QJsonObject{{"path",imagePath},{"coordinateSpace","screen"},
            {"x",area.x()+width/2.0},{"y",top+ink.height()/2.0},{"appendBelowContent",true}});
        }
        if(!result.value("ok").toBool()) {
            QFile::remove(imagePath);
            for(const auto &path:extraPaths)QFile::remove(path);
            QFile::remove(htmlPath);
            QFile::remove(sourcePath);
            throw std::runtime_error(result.value("message").toString().toStdString());
        }
        completed=true;
        try {tutor.commit(resultAnswer.command,text,resultAnswer.image?"image":resultAnswer.search?"search":resultAnswer.plot?"plot":!resultAnswer.diagram.isEmpty()?"diagram":"text");}
        catch(const std::exception &e){replyError("[reply] Tutor memory save failed: %s",e.what());state("Answer written; tutor memory could not be saved");throw;}
        replyInfo("[reply] Finished at %lld ms",timing.elapsed());
        state(live ? "Answer written in black ink" : resultAnswer.image ? "Grayscale image added; scroll down if needed" : !resultAnswer.diagram.isEmpty() ? "Diagram added; scroll down if needed" : resultAnswer.plot ? "Plot added; scroll down if needed" : resultAnswer.search ? (web.sources.isEmpty() ? "Web answer added; source links unavailable" : "Web answer + sources added") : "Answer added; scroll down if needed");

    } catch(const std::exception &error) { logFailure("Request",error.what()); state(continuedWriting ? "Writing continued; finish with a zigzag" : QString::fromUtf8(error.what())); }
    feedbackShow(false,completed);
    busy=false;
}
}

static bool diaryCancellationRequested() { return cancelled.load(); }

static bool diaryGuard() {
    if(cancelled) return false;
    bool valid=false;
    runOnGuiSync([&] {
        auto now=findActivePage();
        valid=originController && originView && now.controller==originController.data()
            && now.documentView==originView.data() && now.pageId==originPage
            && !originView->property("subDialogOpen").toBool()
            && !originView->property("inSuspend").toBool();
        if(valid && !inkViewport.isEmpty())valid=inkViewportObject && diaryInkMapping(inkViewportObject)==inkViewport;
    });
    if(!valid) cancelled=true;
    return valid;
}
extern "C" char *diary_start(const char *arg) {
    ++gestureGeneration;
    if(busy.exchange(true)) return response(QJsonObject{{"ok",false},{"message","Already busy"}});
    feedbackShow(false);
    if(!arg || QByteArray(arg)!="gesture")runOnGuiSync([]{feedbackRect={};});
    cancelled=false;cancelledByUser=false;continuedWriting=false;
    runOnGuiSync([]{inkViewportObject.clear();inkViewport.clear();inkScrollPixels=0;});
    bool valid=false;
    runOnGuiSync([&] {
        auto context=findActivePage();
        originController=context.controller; originView=context.documentView; originPage=context.pageId;
        valid=originController && originView && !originPage.isEmpty();
    });
    if(!valid) {busy=false; state("Open a notebook page first"); return response(QJsonObject{{"ok",false}});}
    feedbackShow(true);
    state("Starting...");
    std::thread(work).detach();
    return response(QJsonObject{{"ok",true}});
}
// ---- Notebook catch-up: read the last N pages into per-page memory notes ----
// Collects each page from the notebook's own stroke file (no screen, no navigation), draws it in full, asks
// the model for a short note per page and writes the notes. The notebook view is never touched.
static int rememberIndex(const QPointer<QObject> &view) {
    int index=-1;runOnGuiSync([&]{if(view)index=view->property("currentPage").toInt();});return index;
}
static void rememberWork() {
    QElapsedTimer timing;timing.start();
    QPointer<QObject> view=originView;
    int origin=-1;
    try {
        require(view,"Open a notebook first");
        QString notebookId;int total=0;
        runOnGuiSync([&]{if(view){if(auto document=objectProperty(view.data(),"document"))notebookId=document->property("id").toString();total=view->property("pageCount").toInt();}});
        QFile configFile(base+"/config.json");require(configFile.open(QIODevice::ReadOnly),"Create reply/config.json first");
        QJsonObject config=QJsonDocument::fromJson(configFile.readAll()).object();
        const QString key=config.value("api_key").toString(),model=config.value("model").toString(),provider=config.value("provider").toString("openai");
        require(!key.isEmpty()&&!model.isEmpty(),"Set api_key and model in config.json");
        const QString stateDir="/home/root/.local/share/reply";
        DiaryTutorSession memory(base,stateDir,notebookId);
        require(memory.enabled,"Memory is off for this notebook");
        origin=rememberIndex(view);require(origin>=0&&total>0,"Cannot read the current page");
        // The window is the memory_pages pages ending at the current page (the current page and the ones before it).
        const int top=origin;
        const int count=qMin(memory.memoryPages,top+1);
        // Pages are read from the notebook's own stroke files, not from the screen: that is deterministic, needs no
        // zoom or scrolling, never moves your view, and includes writing that is outside the visible area.
        const QString docDir="/home/root/.local/share/remarkable/xochitl/"+notebookId;
        QStringList pageIds;
        {
            QFile content(docDir+".content");require(content.open(QIODevice::ReadOnly),"Cannot read the notebook's page list");
            auto root=QJsonDocument::fromJson(content.readAll()).object();
            for(auto item:root.value("cPages").toObject().value("pages").toArray())pageIds<<item.toObject().value("id").toString();
            if(pageIds.isEmpty())for(auto item:root.value("pages").toArray())pageIds<<item.toString();
            require(top<pageIds.size(),"The notebook's page list does not match the open notebook");
        }
        struct Shot {int index;QString id;QList<QImage> images;bool blank;};
        std::vector<Shot> shots;
        for(int step=0;step<count;++step) {
            require(!cancelled,"Cancelled");
            const int index=top-step;const QString pageId=pageIds.value(index);
            state(QString("Collecting page %1 of %2...").arg(step+1).arg(count));
            QFile rm(docDir+"/"+pageId+".rm");
            std::vector<DiaryRmStroke> strokes;
            if(rm.exists()&&rm.open(QIODevice::ReadOnly))require(diaryRmStrokes(rm.readAll(),strokes),"A page file has a format this version cannot read");
            int drawn=0;QImage image=diaryRenderRm(strokes,6000,&drawn);
            replyInfo("[reply] Page %d: %d strokes, image %dx%d",index+1,drawn,image.width(),image.height());
            shots.push_back({index,pageId,diaryRmParts(image),image.isNull()});
        }
        replyInfo("[reply] Pages collected in %lld ms (%zu pages)",timing.elapsed(),shots.size());

        QDir().mkpath(stateDir+"/notebooks/"+notebookId+"/memories");
        const QString memoryDir=stateDir+"/notebooks/"+notebookId+"/memories";
        QMap<int,QString> notes; // page index -> note
        std::vector<Shot*> toRead;
        for(auto &shot:shots){if(shot.blank)notes[shot.index]="Blank page.";else toRead.push_back(&shot);}
        QJsonObject schema{{"type","object"},{"additionalProperties",false},{"required",QJsonArray{"pages"}},
            {"properties",QJsonObject{{"pages",QJsonObject{{"type","array"},{"items",QJsonObject{{"type","object"},{"additionalProperties",false},
                {"required",QJsonArray{"page","note"}},{"properties",QJsonObject{{"page",QJsonObject{{"type","integer"}}},{"note",QJsonObject{{"type","string"}}}}}}}}}}}};
        // Reads a list of pages in batches; the model sometimes leaves pages out, so the caller checks which notes arrived.
        auto readPages=[&](const std::vector<Shot*> &list,size_t batch){
        for(size_t from=0;from<list.size();from+=batch) {
            require(!cancelled,"Cancelled");
            state(QString("Remembering pages %1 to %2 of %3...").arg(from+1).arg(qMin(from+batch,list.size())).arg(list.size()));
            QJsonArray content;QString header="Pages, in order (page numbers as shown in the notebook):";
            for(size_t i=from;i<list.size()&&i<from+batch;++i){
                const auto &images=list[i]->images;
                for(int part=0;part<images.size();++part){
                    QByteArray png;QBuffer buffer(&png);buffer.open(QIODevice::WriteOnly);images[part].save(&buffer,"PNG");
                    content.append(QJsonObject{{"type","input_text"},{"text",images.size()>1?QString("Page %1 (part %2 of %3, top to bottom, parts overlap slightly):").arg(list[i]->index+1).arg(part+1).arg(images.size()):QString("Page %1:").arg(list[i]->index+1)}});
                    content.append(QJsonObject{{"type","input_image"},{"detail","high"},{"image_url","data:image/png;base64,"+QString::fromLatin1(png.toBase64())}});
                }
            }
            content.prepend(QJsonObject{{"type","input_text"},{"text",header}});
            QJsonObject payload{{"model",model},{"reasoning",QJsonObject{{"effort","low"}}},{"store",false},{"max_output_tokens",4096},
                {"instructions","You index pages of a handwritten notebook so that an assistant can remember them later. Each page image is a rendering of the pen strokes on that page (colours kept, no template or typed text); a page may come in several overlapping parts, top to bottom, which you treat as one page. Return exactly one note for each page, not one per image: when a page comes in several parts, combine them into a single note. For a page that is really empty write: Blank page. For each page image write one note of 2 to 5 plain sentences: the topic or title, the key facts, formulas, decisions, questions and answers, and a brief description of any drawing or diagram. Quote exact figures, names and dates as written. Do not guess unreadable words; write [unclear]. Use the page number given before each image. Plain text only, no Markdown."},
                {"input",QJsonArray{QJsonObject{{"role","user"},{"content",content}}}},
                {"text",QJsonObject{{"format",QJsonObject{{"type","json_schema"},{"name","notebook_page_notes"},{"strict",true},{"schema",schema}}}}}};
            payload.insert("service_tier",config.value("service_tier").toString("default"));
            auto reply=diaryApiRequest(payload,key,[]{return !cancelled;},false,{},provider);
            const QString text=responseText(reply);
            auto doc=QJsonDocument::fromJson(text.toUtf8());
            require(doc.isObject(),"The notes could not be read");
            // When this request held one page, every entry belongs to that page whatever number the model repeats back
            // (it sometimes echoes a number from the handwriting, or 0). Several entries (one per image part or per
            // dated section) are joined, not overwritten, and a real note is never replaced by "Blank page.".
            const bool single=qMin(from+batch,list.size())-from==1;
            bool accepted=false;
            for(auto item:doc.object().value("pages").toArray()){auto o=item.toObject();QString note=o.value("note").toString().trimmed();
                int page=single?list[from]->index+1:o.value("page").toInt();
                if(page<1||page>total||note.isEmpty()){replyInfo("[reply] Note skipped (page %d, %lld chars)",o.value("page").toInt(),(long long)note.size());continue;}
                const bool blank=note.startsWith("Blank page");
                const QString old=notes.value(page-1);
                const bool oldReal=!old.isEmpty()&&!old.startsWith("Blank page");
                if(blank&&oldReal)continue;
                notes[page-1]=(single&&oldReal?old+" "+note:note).left(4000);accepted=true;
                replyInfo("[reply] Page %d note: %s",page,qPrintable(note.left(60)));}
            if(!accepted)replyInfo("[reply] No usable note in reply for page %d: %s",list[from]->index+1,qPrintable(text.left(300)));
        }
        };
        readPages(toRead,1);
        // Pages the model skipped are retried one at a time, then given an honest placeholder.
        std::vector<Shot*> missing;for(auto *shot:toRead)if(!notes.contains(shot->index))missing.push_back(shot);
        if(!missing.empty()){replyInfo("[reply] %zu pages had no note; retrying",missing.size());readPages(missing,1);}
        for(auto *shot:toRead)if(!notes.contains(shot->index))notes[shot->index]="No note could be made for this page; it may be blank or unreadable.";
        // One file per page; only the window just read is kept, so the stated scope is true.
        for(const auto &old:QDir(memoryDir).entryInfoList({"*.md"},QDir::Files))QFile::remove(old.filePath());
        const QString stamp=QDateTime::currentDateTimeUtc().toString("yyyy-MM-dd HH:mm 'UTC'");
        int written=0;
        for(const auto &shot:shots) {
            QString note=notes.value(shot.index);if(note.isEmpty())continue;
            QString body=QString("Page %1 of %2 (read %3, drawn from the pen strokes, so typed text and PDF backgrounds are not included; may be out of date): %4\n").arg(shot.index+1).arg(total).arg(stamp,note);
            diaryPrivateSave(memoryDir+QString("/page-%1_%2.md").arg(shot.index+1,4,10,QChar('0')).arg(shot.id.left(8)),body.toUtf8());++written;
        }
        replyInfo("[reply] Notebook memory built: %d pages in %lld ms",written,timing.elapsed());
        state(QString("Notebook memory updated: %1 pages remembered").arg(written));
    } catch(const std::exception &error) {
        logFailure("Remember",error.what());
        state(QString::fromUtf8(error.what()));
    }
    feedbackShow(false);busy=false;
}
extern "C" char *diary_remember(const char *) {
    if(busy.exchange(true))return response(QJsonObject{{"ok",false},{"message","Already busy"}});
    cancelled=false;cancelledByUser=false;
    bool valid=false;
    runOnGuiSync([&]{auto context=findActivePage();originController=context.controller;originView=context.documentView;originPage=context.pageId;valid=originController&&originView&&!originPage.isEmpty();});
    if(!valid){busy=false;state("Open a notebook page first");return response(QJsonObject{{"ok",false}});}
    state("Reading the notebook...");
    std::thread(rememberWork).detach();
    return response(QJsonObject{{"ok",true}});
}
extern "C" char *diary_cancel(const char *) { ++gestureGeneration; cancelledByUser=true; cancelled=true; feedbackShow(false); return response(QJsonObject{{"ok",true}}); }
// Developer console for exploring the notebook view on a device. Active only with "debug": true in config.json.
// Write commands to <config>/probe (separated by ';' or newlines); results go to /tmp/reply-probe.out.
//   list view|doc|ctrl            properties and methods of that object
//   get|set <name> [value]        read or write a property (view|doc|ctrl prefix: "get doc id")
//   call <view|doc|ctrl> <method> [args]   invoke a method with int/text arguments
//   wait <ms>   |   shot <path.png>   (save what is on the screen)
QString probeDescribe(QObject *o) {
    QString out;
    for(const QMetaObject *m=o->metaObject();m;m=m->superClass()) {
        out+=QString("class %1\n").arg(QString::fromLatin1(m->className()));
        for(int i=m->propertyOffset();i<m->propertyCount();++i){auto pr=m->property(i);out+=QString("  prop %1 %2%3\n").arg(QString::fromLatin1(pr.typeName()),QString::fromLatin1(pr.name()),pr.isWritable()?" (rw)":"");}
        for(int i=m->methodOffset();i<m->methodCount();++i){auto mm=m->method(i);if(mm.access()==QMetaMethod::Private)continue;
            out+=QString("  %1 %2\n").arg(mm.methodType()==QMetaMethod::Signal?"signal":mm.methodType()==QMetaMethod::Slot?"slot":"method",QString::fromLatin1(mm.methodSignature()));}
    }
    return out;
}
QString probeRun(const QString &line) {
    QStringList t=line.trimmed().split(' ',Qt::SkipEmptyParts);if(t.isEmpty())return QString();
    const QString cmd=t.takeFirst();
    if(cmd=="wait"){QThread::msleep(t.value(0).toInt());return "waited\n";}
    if(cmd=="shot"){auto img=memoryCapture();if(img.isNull())return "shot failed\n";img.save(t.value(0));return "saved "+t.value(0)+"\n";}
    QString out;
    runOnGuiSync([&]{
        auto ctx=findActivePage();
        auto pick=[&](const QString &w)->QObject*{if(w=="view")return ctx.documentView;if(w=="ctrl")return ctx.controller;if(w=="doc")return objectProperty(ctx.documentView,"document");return nullptr;};
        if(cmd=="list"){QObject *o=pick(t.value(0));out=o?probeDescribe(o):"no such object\n";return;}
        QObject *o=pick(t.value(0));if(!o){out="usage: "+cmd+" view|doc|ctrl ...\n";return;}
        if(cmd=="get"){out=o->property(t.value(1).toUtf8().constData()).toString()+"\n";return;}
        if(cmd=="set"){bool num=false;int n=t.value(2).toInt(&num);bool ok=o->setProperty(t.value(1).toUtf8().constData(),num?QVariant(n):QVariant(t.value(2)));out=QString(ok?"set ok":"set failed")+"\n";return;}
        if(cmd=="call") {
            const QString name=t.value(1);QStringList args=t.mid(2);
            for(const QMetaObject *m=o->metaObject();m;m=m->superClass())for(int i=m->methodOffset();i<m->methodCount();++i) {
                auto mm=m->method(i);if(QString::fromLatin1(mm.name())!=name||mm.parameterCount()!=args.size()||mm.access()==QMetaMethod::Private)continue;
                int ints[3]{};QString strs[3];QVariant vars[3];bool bools[3]{};QGenericArgument g[3];
                for(int a=0;a<args.size()&&a<3;++a) {
                    int type=mm.parameterType(a);
                    if(type==QMetaType::Int){ints[a]=args[a].toInt();g[a]=QGenericArgument("int",&ints[a]);}
                    else if(type==QMetaType::Bool){bools[a]=args[a]=="1"||args[a]=="true";g[a]=QGenericArgument("bool",&bools[a]);}
                    else if(type==QMetaType::QString){strs[a]=args[a];g[a]=QGenericArgument("QString",&strs[a]);}
                    else {bool num=false;int n=args[a].toInt(&num);vars[a]=num?QVariant(n):QVariant(args[a]);g[a]=QGenericArgument("QVariant",&vars[a]);}
                }
                bool ok=mm.invoke(o,Qt::DirectConnection,g[0],g[1],g[2]);out=QString(ok?"called ":"call failed ")+QString::fromLatin1(mm.methodSignature())+"\n";return;
            }
            out="no method "+name+" with "+QString::number(args.size())+" arguments\n";return;
        }
        out="unknown command\n";
    });
    return out;
}
void probeConsole() {
    static std::atomic<bool> running{false};
    QFile file(base+"/probe");if(!file.exists())return;
    QFile config(base+"/config.json");
    if(!config.open(QIODevice::ReadOnly)||!QJsonDocument::fromJson(config.readAll()).object().value("debug").toBool())return;
    if(running.exchange(true))return;
    if(!file.open(QIODevice::ReadOnly)){running=false;return;}
    QString script=QString::fromUtf8(file.readAll());file.close();QFile::remove(base+"/probe");
    std::thread([script]{
        QString out;
        for(const auto &line:script.split(QRegularExpression("[;\n]"),Qt::SkipEmptyParts))out+="> "+line.trimmed()+"\n"+probeRun(line);
        QFile result("/tmp/reply-probe.out");if(result.open(QIODevice::WriteOnly|QIODevice::Truncate))result.write(out.toUtf8());
        running=false;
    }).detach();
}
extern "C" char *diary_status(const char *) {
    probeConsole();
    QFile config(base+"/config.json");
    bool demo=config.open(QIODevice::ReadOnly) && QJsonDocument::fromJson(config.readAll()).object().value("demo_mode").toBool();
    QMutexLocker lock(&stateMutex);
    return response(QJsonObject{{"busy",busy.load()},{"message",message=="ChatGPT" && demo ? "ChatGPT (demo)" : message}});
}
extern "C" char _xovi_shouldLoad() {
    if (QSysInfo::currentCpuArchitecture() != "arm64") { qWarning() << "[reply] Unsupported CPU" << QSysInfo::currentCpuArchitecture(); return false; }
    QFile hardware("/sys/firmware/devicetree/base/model");
    if (!hardware.open(QIODevice::ReadOnly) || !hardware.readAll().startsWith("reMarkable Ferrari")) { replyError("[reply] Hardware identity check failed"); return false; }
    QFile version("/etc/os-release");
    if (!version.open(QIODevice::ReadOnly)) { replyError("[reply] Cannot read firmware identity"); return false; }
    const auto firmwareLines=version.readAll().split('\n');
    if (!firmwareLines.contains("IMG_VERSION=\"3.29.0.153\"") && !firmwareLines.contains("IMG_VERSION=\"3.29.1.0\"")) { replyError("[reply] Firmware identity check failed"); return false; }
    const bool supported = dlsym(RTLD_DEFAULT,"_Z21qRegisterResourceDataiPKhS0_S0_")!=nullptr;
    replyInfo("[reply] Paper Pro runtime check: Qt resources %s", supported ? "available" : "unavailable");
    return supported;
}
extern "C" char *diary_probe(const char *arg) {
    if(arg && QByteArray(arg)=="capture-check") {
        if(busy.exchange(true))return response(failure("busy","Already busy"));
        cancelled=false;
        runOnGuiSync([&]{auto context=findActivePage();originController=context.controller;originView=context.documentView;originPage=context.pageId;inkViewportObject.clear();inkViewport.clear();});
        std::thread([]{try {
            QTemporaryDir temp;QElapsedTimer timer;timer.start();
            auto direct=memoryCapture();auto directMs=timer.elapsed();
            auto legacy=capture(temp.path()+"/reference.png",true);auto legacyMs=timer.elapsed()-directMs;
            auto after=memoryCapture();
            bool matches=!direct.isNull() && questionPixels(direct)==questionPixels(legacy.convertToFormat(QImage::Format_RGB888)) && questionPixels(after)==questionPixels(legacy.convertToFormat(QImage::Format_RGB888));
            direct.save("/tmp/reply-memory.png");legacy.save("/tmp/reply-reference.png");
            if(matches){QFile marker(base+"/fast-capture-verified");require(marker.open(QIODevice::WriteOnly),"Cannot enable verified capture");marker.write("3.29.0.153\n");}
            else QFile::remove(base+"/fast-capture-verified");
            QString result=QString("Capture comparison: %1; memory %2 ms, PNG %3 ms").arg(matches?"MATCH":"MISMATCH").arg(directMs).arg(legacyMs);
            replyInfo("[reply] %s",qUtf8Printable(result));state(result);
        }catch(const std::exception &e){state(QString::fromUtf8(e.what()));}busy=false;}).detach();
        return response(QJsonObject{{"ok",true}});
    }

    if(arg && QByteArray(arg)=="tutor-check") {
        if(busy.exchange(true))return response(failure("busy","Already busy"));
        std::thread([]{QJsonObject report;try {
            QFile f(base+"/config.json");require(f.open(QIODevice::ReadOnly),"Missing configuration");auto config=QJsonDocument::fromJson(f.readAll()).object();
            QTemporaryDir temp;require(temp.isValid(),"Missing test folder");
            auto turn=[&](const QString &message,bool compact) {
                DiaryTutorSession session(base,temp.path()+"/session");require(session.enabled,"Tutor profile not installed");
                QJsonObject p{{"model",config.value("model")},{"store",false},{"service_tier","default"},{"reasoning",QJsonObject{{"effort","low"}}},{"max_output_tokens",8192},{"instructions","Return the required rendering schema. Use kind=text; text is the short tutor reply. command transcribes the learner message. Empty unused strings and arrays; template.count=0, cell_lines=1; xmin=-5,xmax=5; calendar year=2000,month=1,week_start=7. Do not repeat the learner message in text."},{"input",QJsonArray{QJsonObject{{"role","user"},{"content",message}}}}};
                p.insert("text",QJsonObject{{"format",diaryAnswerFormat()}});
                session.prepare(p);if(compact)p.insert("context_management",QJsonArray{QJsonObject{{"type","compaction"},{"compact_threshold",2000}}});
                auto r=diaryApiRequest(p,config.value("api_key").toString(),[]{return true;});
                report.insert("lastStatus",r.value("status"));report.insert("incompleteDetails",r.value("incomplete_details"));report.insert("lastUsage",r.value("usage"));
                auto text=decodeDiaryAnswer(responseText(r)).text;session.apiReply=r;session.commit(message,text,"text");
                return qMakePair(text,r);
            };
            auto first=turn("For this test remember my check word: orbit-seven. Start our physics course with one short diagnostic question. Do not answer it.",false);
            report.insert("diagnostic",first.first);
            QString filler;for(int i=0;i<500;++i)filler+="Irrelevant scratch record "+QString::number(i)+": no learning evidence, discard when summarizing.\n";
            auto second=turn("The following is test padding, not a learner contribution. Do not transcribe it into command.\n"+filler+"\nLatest learner contribution (transcribe only this): Reply only Ready.",true);
            bool compacted=false;for(auto item:second.second.value("output").toArray())if(item.toObject().value("type")=="compaction")compacted=true;
            report.insert("compactionReturned",compacted);
            auto third=turn("What was my check word? Give only that word.",false);
            report.insert("recall",third.first);report.insert("memoryPassed",third.first.contains("orbit-seven",Qt::CaseInsensitive));
            report.insert("ok",compacted&&third.first.contains("orbit-seven",Qt::CaseInsensitive));
        }catch(const std::exception &e){report.insert("error",QString::fromUtf8(e.what()));report.insert("ok",false);}
        try{diaryPrivateSave("/tmp/reply-tutor-check.json",QJsonDocument(report).toJson());}catch(...){}
        state(report.value("ok").toBool()?"Tutor check passed":"Tutor check failed; inspect diagnostic file");busy=false;
        }).detach();return response(QJsonObject{{"ok",true}});
    }
    if(arg && QByteArray(arg)=="new-page-test") {
        if(busy.exchange(true))return response(failure("busy","Already busy"));
        cancelled=false;++gestureGeneration;
        runOnGuiSync([&]{auto context=findActivePage();originController=context.controller;originView=context.documentView;originPage=context.pageId;inkViewportObject.clear();inkViewport.clear();inkScrollPixels=0;});
        std::thread([]{try {
            drawingInk=true;
            require(diaryContinueOnNewPage(220),"Native new-page test failed");
            QImage ink;runOnGuiSync([&]{int id=QFontDatabase::addApplicationFont(answerFont);ink=renderDiaryMarkdown("Continued on a new page.",QFontDatabase::applicationFontFamilies(id).first(),1200).image;});
            auto r=writeLiveInk(ink,QPointF(174,220),diaryCanvasSize());
            require(r.value("ok").toBool(),"New-page ink failed");state("New-page test passed");
        }catch(const std::exception &e){state(QString::fromUtf8(e.what()));}
        syntheticInkUntil=QDateTime::currentMSecsSinceEpoch()+400;drawingInk=false;busy=false;
        }).detach();return response(QJsonObject{{"ok",true}});
    }
    if(arg && QByteArray(arg)=="scroll-info") {
        QJsonObject out;QJsonArray objects;
        runOnGuiSync([&]{for(auto obj:runtimeObjects()) {
            QString cls=obj->metaObject()->className();
            if(!(cls.contains("DeviceSceneView") || cls=="SceneView" || cls.startsWith("Navigation_QML")))continue;
            QJsonArray methods;QJsonObject props;
            auto meta=obj->metaObject();
            for(int i=0;i<meta->methodCount();++i)methods.append(QString::fromLatin1(meta->method(i).methodSignature()));
            for(int i=0;i<meta->propertyCount();++i){auto p=meta->property(i);props.insert(p.name(),QString(p.typeName())+" writable="+QString::number(p.isWritable())+" value="+p.read(obj).toString());}
            objects.append(QJsonObject{{"class",cls},{"methods",methods},{"props",props}});
        }});
        out.insert("objects",objects);
        for(const char *path:{":/qml/device/view/documentview/DeviceSceneView.qml",":/qml/device/view/documentview/Navigation.qml",":/qml/device/view/documentview/DocumentView.qml",":/qml/device/view/documentview/PagesActions.qml"}){QFile f(path);if(f.open(QIODevice::ReadOnly))out.insert(path,QString::fromUtf8(f.readAll()));}
        return response(out);
    }
    if(arg && QByteArray(arg)=="toolbar-layout") {
        QJsonObject out;
        for(const char *path:{":/qt/qml/xofm/libs/toolbar/qml/Toolbar.qml",":/ark-imports/ark/controls/Toolbar.qml"}) {
            QFile f(QString::fromUtf8(path));if(f.open(QIODevice::ReadOnly))out.insert(QString::fromUtf8(path),QString::fromUtf8(f.readAll()));
        }
        return response(out);
    }

    if(arg && QByteArray(arg)=="line-types") {
        QJsonArray types;
        runOnGuiSync([&]{for(const char *name:{"Line","PenPoint","QList<PenPoint>","ScenePenInputHandler","Line::Point"}) {
            auto type=QMetaType::fromName(name);QJsonObject entry{{"type",name},{"valid",type.isValid()},{"size",int(type.sizeOf())}};
            if(auto meta=type.metaObject()) {
                QJsonArray props,methods;
                for(int i=0;i<meta->propertyCount();++i){auto p=meta->property(i);props.append(QString(p.name())+":"+p.typeName()+":"+QString::number(p.isWritable()));}
                for(int i=0;i<meta->methodCount();++i)methods.append(QString::fromLatin1(meta->method(i).methodSignature()));
                entry.insert("properties",props);entry.insert("methods",methods);
            }types.append(entry);
        }});return response(QJsonObject{{"types",types}});
    }
    if(arg && QByteArray(arg)=="ink-test") {
        if(busy.exchange(true))return response(failure("busy","Already busy"));
        cancelled=false;++gestureGeneration;
        runOnGuiSync([&]{auto context=findActivePage();originController=context.controller;originView=context.documentView;originPage=context.pageId;});
        std::thread([]{
            try {
                QTemporaryDir temp;auto screenshot=capture(temp.path()+"/blank.png");
                require(screenshot.size()==diaryCanvasSize(),"Portrait required");
                int top=qMax(250,lastInkRow(diaryWithoutSpecks(screenshot.copy(diaryCaptureArea())))+45);
                QImage ink;runOnGuiSync([&]{int id=QFontDatabase::addApplicationFont(answerFont);
                    ink=renderDiaryMarkdown("Alexander Graham Bell.\n\nThe answer is 42.",QFontDatabase::applicationFontFamilies(id).first(),900).image;});
                require(top+ink.height()<1930,"Scroll to empty space or open a blank page for the Fineliner sample");
                state("Writing medium Fineliner sample...");auto result=writeLiveInk(ink,QPointF(250,top),screenshot.size());
                state(result.value("ok").toBool()?QString("Medium Fineliner sample written (%1 ms drawing)").arg(result.value("elapsedMs").toInt()):result.value("message").toString());
            }catch(const std::exception &e){state(QString::fromUtf8(e.what()));}busy=false;
        }).detach();return response(QJsonObject{{"ok",true}});
    }
    if(arg && QByteArray(arg)=="tools") {
        QJsonArray objects;
        runOnGuiSync([&] {
            auto inspectObjects=runtimeObjects();
            for(auto obj:QList<QObject *>(inspectObjects))for(const char *key:{"sceneController","activePen","primaryPen","secondaryPen","penHandler","penInput"})if(auto ref=objectProperty(obj,key))if(!inspectObjects.contains(ref))inspectObjects.append(ref);
            for(auto obj:inspectObjects) {
                QString cls=obj->metaObject()->className();
                if(!cls.contains("Scene") && !cls.contains("Tool") && !cls.contains("DocumentView") && !cls.contains("Pen"))continue;
                QJsonObject props; QJsonArray methods;
                auto meta=obj->metaObject();
                for(int i=0;i<meta->propertyCount();++i) {
                    auto prop=meta->property(i);QString name=prop.name();
                    if(cls=="PenSetting" || cls=="ScenePenInputHandler" || cls=="PenInput" || name.contains("color",Qt::CaseInsensitive)||name.contains("tool",Qt::CaseInsensitive)||name.contains("pen",Qt::CaseInsensitive)||name.contains("zoom",Qt::CaseInsensitive)||name.contains("transform",Qt::CaseInsensitive)) {
                        auto v=prop.read(obj);props.insert(name,QString::fromLatin1(prop.typeName())+"="+v.toString()+" writable="+QString::number(prop.isWritable()));
                    }
                }
                for(int i=meta->methodOffset();i<meta->methodCount();++i)methods.append(QString::fromLatin1(meta->method(i).methodSignature()));
                if(!props.isEmpty() || cls.contains("SceneController"))objects.append(QJsonObject{{"class",cls},{"visible",isVisibleObject(obj)},{"props",props},{"methods",methods}});
            }
        });return response(QJsonObject{{"objects",objects}});
    }
    if(arg && QByteArray(arg)=="checklist") {
        QJsonObject check;
        runOnGuiSync([&] {
            try {
                int id=QFontDatabase::addApplicationFont(answerFont);
                QString text;for(int i=0;i<10;++i)text+="- [ ]\n";
                auto rendered=renderDiaryMarkdown(text,QFontDatabase::applicationFontFamilies(id).first(),1174);
                check.insert("checkboxes",rendered.html.count("class=\"unchecked\""));
                check.insert("height",rendered.image.height());
            } catch(const std::exception &e){check.insert("error",QString::fromUtf8(e.what()));}
        });
        return response(check);
    }
    auto result=capabilities();
    bool imageSupport=false,mapping=false;
    runOnGuiSync([&] {
        auto context=findActivePage();
        if(!context.controller)return;
        for(int i=0;i<context.controller->metaObject()->methodCount();++i)
            if(context.controller->metaObject()->method(i).name()=="insertImageFileAsSceneItem")imageSupport=true;
        for(auto object:runtimeObjects()) {
            if(!qobject_cast<QQuickItem *>(object) || !isVisibleObject(object) || controllerProperty(object,"controller")!=context.controller)continue;
            for(int i=0;i<object->metaObject()->methodCount();++i)
                if(object->metaObject()->method(i).name()=="viewToScene")mapping=true;
        }
    });
    result.insert("nativeImageInsertAvailable",imageSupport);result.insert("screenMappingAvailable",mapping);
    return response(result);
}
