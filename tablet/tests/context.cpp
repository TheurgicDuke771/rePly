// Every request about a page (reading, web search, picture) must carry the same context.
// A local server records what is really sent, for Claude and for OpenAI.
#define DIARY_API_TEST_URL qEnvironmentVariable("DIARY_TEST_URL")
#include "../src/api.h"
#include "../src/tutor.h"
#include "../src/webanswer.h"
#include "../src/svgimage.h"
#include "../src/plot.h"
#include "../src/freshness.h"
#include <QGuiApplication>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <cassert>
#include <iostream>
#include <thread>
static QJsonObject reply(const QJsonObject &fields) {
    const auto text=QString::fromUtf8(QJsonDocument(fields).toJson(QJsonDocument::Compact));
    return {{"status","completed"},{"output",QJsonArray{QJsonObject{{"type","message"},{"role","assistant"},{"content",QJsonArray{QJsonObject{{"type","output_text"},{"text",text}}}}}}}};
}
static QString dump(const QJsonValue &v){return QString::fromUtf8(QJsonDocument(QJsonObject{{"v",v}}).toJson(QJsonDocument::Compact));}
int main(int argc,char **argv) {
    QGuiApplication app(argc,argv);QTcpServer server;assert(server.listen(QHostAddress::LocalHost,0));
    qputenv("DIARY_TEST_URL",QString("http://127.0.0.1:%1/").arg(server.serverPort()).toUtf8());
    QMutex mutex;QList<QJsonObject> bodies;
    QObject::connect(&server,&QTcpServer::newConnection,&app,[&]{
        auto socket=server.nextPendingConnection();auto buffer=std::make_shared<QByteArray>();
        QObject::connect(socket,&QTcpSocket::readyRead,socket,[&,socket,buffer]{
            *buffer+=socket->readAll();int end=buffer->indexOf("\r\n\r\n");if(end<0)return;
            int length=0;for(auto line:buffer->left(end).split('\n'))if(line.toLower().startsWith("content-length:"))length=line.mid(15).trimmed().toInt();
            if(buffer->size()<end+4+length)return;
            auto body=QJsonDocument::fromJson(buffer->mid(end+4,length)).object();buffer->remove(0,end+4+length);
            {QMutexLocker lock(&mutex);bodies<<body;}
            QByteArray data=body.contains("messages")?R"({"stop_reason":"end_turn","content":[{"type":"text","text":"ok"}]})":R"({"status":"completed","output":[]})";
            socket->write("HTTP/1.1 200 OK\r\nContent-Type: application/json\r\nContent-Length: "+QByteArray::number(data.size())+"\r\nConnection: keep-alive\r\n\r\n"+data);
        });
    });
    QTemporaryDir d;const QString cfg=d.path()+"/cfg",state=d.path()+"/state";
    QDir().mkpath(cfg+"/notebooks/work");QDir().mkpath(state+"/notebooks/work/memories");
    diaryPrivateSave(cfg+"/notebooks/work/context.md","BACKGROUND-FACT: garden");
    diaryPrivateSave(state+"/notebooks/work/memories/page-0101_aaaaaaaa.md","Page 101: NOTE-FACT tomatoes");
    // A normal answer, then a search whose routing envelope held an answer that was never shown,
    // a picture and a table.
    {DiaryTutorSession t(cfg,state,"work");
     t.apiReply=reply({{"kind","text"},{"command","q1"},{"text","ANSWER-ONE use compost"}});t.commit("QUESTION-ONE","ANSWER-ONE use compost","text");
     t.apiReply=reply({{"kind","text"},{"command","q2"},{"text","NEVER-SHOWN"}});t.commit("QUESTION-TWO","ANSWER-TWO per bed","search");
     t.apiReply=reply({{"kind","image"},{"command","q3"},{"text","PICTURE-THREE"}});t.commit("QUESTION-THREE","PICTURE-THREE","image");
     t.apiReply=reply({{"kind","table"},{"command","q4"},{"text",""},{"template",QJsonObject{{"columns",QJsonArray{"TABLE-FOUR"}}}}});t.commit("QUESTION-FOUR","| TABLE-FOUR |","text");}
    DiaryTutorSession t(cfg,state,"work");
    auto talk=t.conversation();assert(talk.size()==8);
    for(int i=0;i<8;++i)assert(talk[i].toObject()["role"].toString()==(i%2?"assistant":"user"));
    assert(talk[1].toObject()["content"]=="ANSWER-ONE use compost"&&talk[3].toObject()["content"]=="ANSWER-TWO per bed");
    assert(talk[5].toObject()["content"].toString().startsWith("[Shown on the page as a picture] PICTURE-THREE"));
    assert(talk[7].toObject()["content"].toString().contains("TABLE-FOUR"));

    const QString question="Currently every bed has tomatoes. Does it change what you mention above? Also: search crop rotation";
    const QJsonObject page{{"type","input_image"},{"image_url","data:image/png;base64,UEFHRQ=="}};
    const QJsonObject config{{"model","claude-test"},{"reasoning_effort","medium"}};
    auto build=[&](const DiaryTutorSession &s,const QString &model) {
        QJsonObject read{{"model",model},{"instructions","READ"},{"input",QJsonArray{QJsonObject{{"role","user"},{"content",QJsonArray{QJsonObject{{"type","input_text"},{"text",question}},page}}}}}};
        s.prepare(read);
        auto search=diarySearchPayload("crop rotation rules",model,"UTC");s.prepareFollowUp(search,page,question,"Search the web:\ncrop rotation rules");
        auto picture=diarySvgPayload("a diagram",config);picture.insert("model",model);s.prepareFollowUp(picture,page,question,"Draw this picture:\na diagram");
        return QList<QJsonObject>{read,search,picture};
    };
    std::thread worker([&]{
        for(const QString provider:{"anthropic","openai"})for(auto p:build(t,provider=="anthropic"?"claude-test":"gpt-test"))
            diaryApiRequest(p,"test-only",[]{return true;},false,{},provider);
        QMetaObject::invokeMethod(&app,&QCoreApplication::quit,Qt::QueuedConnection);
    });
    QTimer::singleShot(10000,&app,[]{std::abort();});app.exec();worker.join();
    assert(bodies.size()==6);
    for(int i=0;i<6;++i) {
        const auto &b=bodies[i];const bool claude=i<3;
        const QString all=dump(b),system=b.value(claude?"system":"instructions").toString();
        const auto messages=b.value(claude?"messages":"input").toArray();
        assert(system.contains("BACKGROUND-FACT")&&system.contains("NOTE-FACT")&&system.contains("NOTEBOOK MEMORY SCOPE"));
        // Same conversation in the same order, then the page with the question as written.
        assert(messages.size()==9);
        for(const auto &fact:{"QUESTION-ONE","ANSWER-ONE","QUESTION-TWO","ANSWER-TWO","QUESTION-THREE","PICTURE-THREE","QUESTION-FOUR","TABLE-FOUR"})assert(all.count(fact)==1);
        assert(!all.contains("NEVER-SHOWN")&&!all.contains("Delivered on the tablet"));
        for(int k=0;k<8;++k)assert(dump(messages[k])==dump(bodies[claude?0:3].value(claude?"messages":"input").toArray()[k]));
        const QString last=dump(messages[8]);assert(last.contains("UEFHRQ==")&&last.contains("what you mention above"));
        // Only the reading step gets the rules for transcribing into the answer schema.
        assert(system.contains("PERSONAL NOTEBOOK ASSISTANT MODE")==(i%3==0));
        if(i%3==1)assert(last.contains("crop rotation rules")&&!b.value("tools").toArray().isEmpty());
    }
    // 20 exchanges that were all searches reach Claude complete: 40 messages and the request.
    DiaryTutorSession busy(cfg,state,"busy");
    for(int i=0;i<25;++i){busy.apiReply=reply({{"kind","search"},{"command","c"},{"text","query"}});busy.commit(QString("B%1.").arg(i),QString("A%1.").arg(i),"search");}
    for(auto p:build(DiaryTutorSession(cfg,state,"busy"),"claude-test")) {
        auto m=tomClaudePayload(p)["messages"].toArray();assert(m.size()==41);
        assert(dump(m[0]).contains("B5.")&&dump(m[39]).contains("A24.")&&!dump(QJsonArray(m)).contains("B4."));
    }
    // Memory off, or a new notebook: the later steps still see the page and the question.
    QDir().mkpath(cfg+"/notebooks/off");diaryPrivateSave(cfg+"/notebooks/off/agent.json",R"({"memory":false})");
    for(auto id:{"off","new"})for(auto p:build(DiaryTutorSession(cfg,state,id),"claude-test")) {
        assert(p["input"].toArray().size()==1&&dump(p["input"]).contains("UEFHRQ==")&&dump(p["input"]).contains("what you mention above"));
        assert(p["instructions"].toString().contains("NOTEBOOK MEMORY SCOPE")==(QString(id)=="new"));
    }
    // OpenAI history: a compaction record is kept in place, reasoning records are not replayed.
    DiaryTutorSession compact(cfg,state,"compact");
    compact.history=QJsonArray{QJsonObject{{"type","compaction"},{"encrypted_content","SEALED"}},QJsonObject{{"role","user"},{"content","q"}},QJsonObject{{"type","reasoning"},{"id","rs"}},QJsonObject{{"type","message"},{"role","assistant"},{"content",QJsonArray{QJsonObject{{"type","output_text"},{"text","plain"}}}}}};
    auto c=compact.conversation();assert(c.size()==3&&c[0].toObject()["encrypted_content"]=="SEALED"&&c[2].toObject()["content"]=="plain");
    // Too many page notes: the newest pages stay.
    QDir().mkpath(state+"/notebooks/big/memories");
    for(int i=1;i<=40;++i)diaryPrivateSave(state+QString("/notebooks/big/memories/page-%1_x.md").arg(i,4,10,QChar('0')),QByteArray("Page ")+QByteArray::number(i)+": "+QByteArray(3990,'x'));
    DiaryTutorSession big(cfg,state,"big");
    assert(big.memoryNotes.contains("Page 40:")&&!big.memoryNotes.contains("Page 1:")&&big.notePages>=20&&big.notePages<40);
    assert(big.memoryNotes.indexOf("Page 39:")<big.memoryNotes.indexOf("Page 40:"));
    std::cout<<"Shared context tests passed\n";
}
