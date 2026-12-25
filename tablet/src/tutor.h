#pragma once
#include <QFile>
#include <QSaveFile>
#include <QDir>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonArray>
#include <QDateTime>
#include <QFileInfo>
#include <QUuid>
#include <QRegularExpression>
#include <stdexcept>

inline void diaryPrivateSave(const QString &path,const QByteArray &bytes) {
    QSaveFile file(path);file.setDirectWriteFallback(false);
    if(!file.open(QIODevice::WriteOnly))throw std::runtime_error("Cannot save tutor memory");
    file.setPermissions(QFileDevice::ReadOwner|QFileDevice::WriteOwner);
    if(file.write(bytes)!=bytes.size()||!file.commit())throw std::runtime_error("Cannot commit tutor memory");
}
inline QJsonArray diaryTutorCarry(QJsonArray prior,const QJsonObject &reply) {
    for(auto item:reply.value("output").toArray())prior.append(item);
    int last=-1;
    for(int i=0;i<prior.size();++i)if(prior[i].toObject().value("type")=="compaction")last=i;
    if(last>=0){QJsonArray compact;for(int i=last;i<prior.size();++i)compact.append(prior[i]);return compact;}
    return prior;
}
// Per-notebook memory layout (created on first use, no mapping file needed):
//   <config>/notebooks/<id>/agent.json   {"memory":true,"recent_exchanges":20,"memory_pages":25}
//   <config>/notebooks/<id>/context.md   optional background; its presence switches on the tutor persona
//   <state>/notebooks/<id>/recent/       session.json + turns/ (the replayed question/answer history)
//   <state>/notebooks/<id>/memories/     <page-id>.md notes on earlier pages
inline bool diaryNotebookIdValid(const QString &id) {return QRegularExpression("^[A-Za-z0-9_-]{1,64}$").match(id).hasMatch();}
class DiaryTutorSession {
    QString folder,settingsFile;
    int recentExchanges=20;
public:
    bool enabled=false;QString profile;QString memoryNotes;int notePages=0;bool persona=false;int memoryPages=25;QJsonArray history;QJsonObject apiReply;
    static QString readText(const QString &path,qint64 limit,const char *what) {
        QFile f(path);if(!f.exists())return QString();
        if(!f.open(QIODevice::ReadOnly)||f.size()>limit)throw std::runtime_error(what);
        return QString::fromUtf8(f.readAll());
    }
    static void copyTree(const QString &from,const QString &to) {
        QDir().mkpath(to);
        for(const auto &entry:QDir(from).entryInfoList(QDir::Files|QDir::Dirs|QDir::NoDotAndDotDot)) {
            if(entry.isDir())copyTree(entry.filePath(),to+"/"+entry.fileName());
            else if(!QFile::exists(to+"/"+entry.fileName()))QFile::copy(entry.filePath(),to+"/"+entry.fileName());
        }
    }
    void loadHistory() {
        QFile state(folder+"/session.json");
        if(!state.exists())return;
        if(!state.open(QIODevice::ReadOnly)||state.size()>16*1024*1024)throw std::runtime_error("Cannot read tutor memory");
        QJsonParseError error;auto doc=QJsonDocument::fromJson(state.readAll(),&error);
        if(error.error!=QJsonParseError::NoError||!doc.isObject()||!doc.object().value("input").isArray())throw std::runtime_error("Tutor memory is damaged; preserved for recovery");
        history=doc.object().value("input").toArray();
    }
    DiaryTutorSession(const QString &configDir,const QString &stateDir,const QString &documentId=QString()):folder(stateDir) {
        if(documentId.isNull()) { // Global (non-notebook) tutor: one profile, one history.
            profile=readText(configDir+"/tutor-context.md",128*1024,"Cannot read tutor context");
            if(profile.isNull())return;
            QString project=readText(configDir+"/tutor-project-context.md",128*1024,"Cannot read project context");
            if(!project.isNull())profile+="\n\n"+project;
            if(profile.trimmed().isEmpty())throw std::runtime_error("Tutor context is empty");
            enabled=persona=true;loadHistory();return;
        }
        if(documentId.isEmpty())return;
        if(!diaryNotebookIdValid(documentId))throw std::runtime_error("Invalid notebook id");
        const QString nbConfig=configDir+"/notebooks/"+documentId,nbState=stateDir+"/notebooks/"+documentId;
        folder=nbState+"/recent";
        // Older installs mapped notebooks to agents in agents.json; adopt that agent's context and history once.
        QFile routes(configDir+"/agents.json");
        if(!QFile::exists(nbConfig) && routes.exists()) {
            if(!routes.open(QIODevice::ReadOnly))throw std::runtime_error("Cannot read notebook agents");
            QJsonParseError error;auto mapping=QJsonDocument::fromJson(routes.readAll(),&error);
            if(error.error!=QJsonParseError::NoError||!mapping.isObject())throw std::runtime_error("Invalid notebook agents");
            QString agent=mapping.object().value(documentId).toString();
            if(!agent.isEmpty()) {
                if(!QRegularExpression("^[a-z][a-z0-9_-]{0,63}$").match(agent).hasMatch())throw std::runtime_error("Invalid notebook agent name");
                const QString oldConfig=configDir+"/agents/"+agent,oldState=stateDir+"/agents/"+agent;
                if(!QFile::exists(oldConfig+"/tutor-context.md"))throw std::runtime_error("Notebook agent profile missing");
                if(!QDir().mkpath(nbConfig))throw std::runtime_error("Cannot create notebook folder");
                QString text=readText(oldConfig+"/tutor-context.md",128*1024,"Cannot read tutor context");
                QString project=readText(oldConfig+"/tutor-project-context.md",128*1024,"Cannot read project context");
                if(!project.isNull())text+="\n\n"+project;
                diaryPrivateSave(nbConfig+"/context.md",text.toUtf8());
                if(QFile::exists(oldState+"/session.json")){copyTree(oldState,folder);}
            }
        }
        settingsFile=nbConfig+"/agent.json";
        QFile settings(settingsFile);
        if(settings.exists()) {
            if(!settings.open(QIODevice::ReadOnly)||settings.size()>64*1024)throw std::runtime_error("Cannot read notebook settings");
            QJsonParseError error;auto doc=QJsonDocument::fromJson(settings.readAll(),&error);
            if(error.error!=QJsonParseError::NoError||!doc.isObject())throw std::runtime_error("Invalid notebook settings");
            auto o=doc.object();
            if(o.contains("memory")&&!o.value("memory").toBool(true))return; // memory switched off for this notebook
            recentExchanges=qBound(1,o.value("recent_exchanges").toInt(20),100);
            memoryPages=qBound(1,o.value("memory_pages").toInt(25),100);
        }
        profile=readText(nbConfig+"/context.md",128*1024,"Cannot read tutor context");
        persona=!profile.trimmed().isEmpty();
        // Notes on earlier pages, newest page last; written by the catch-up reader, never by hand.
        QDir memories(nbState+"/memories");
        auto notes=memories.entryInfoList({"*.md"},QDir::Files,QDir::Name);
        // Over the limit, the oldest pages are left out, never the newest.
        for(int i=notes.size()-1;i>=0;--i) {
            const QString text=readText(notes[i].filePath(),32*1024,"Cannot read notebook memory")+"\n";
            if(memoryNotes.size()+text.size()>96*1024)break;
            memoryNotes.prepend(text);++notePages;
        }
        enabled=true;loadHistory();
    }
    static QString personaPolicy() {return QString::fromUtf8("\nPERSONAL NOTEBOOK ASSISTANT MODE: The following notebook policy overrides generic complete-solution, no-follow-up and latest-question rules. Read the latest LEARNER CONTRIBUTION, including an attempted answer without a question mark. command must transcribe that contribution faithfully (including errors) with only enough context to identify the exercise. Do not turn a wrong learner answer into a corrected transcription. Use the persistent history to identify the outstanding question. Old assistant messages may be structured rendering envelopes; their text field was the lesson. Historical images are represented by their transcribed contribution; ask if a missing visual detail matters.\n");}
    // Keep only the newest `recentExchanges` exchanges (a user message and what follows it).
    QJsonArray recent() const {
        int users=0;for(auto item:history)if(item.toObject().value("role").toString()=="user")++users;
        if(users<=recentExchanges)return history;
        int skip=users-recentExchanges,seen=0;QJsonArray out;
        for(auto item:history){if(item.toObject().value("role").toString()=="user")++seen;if(seen>skip)out.append(item);}
        return out;
    }
    int exchangesKept() const {
        int users=0;for(auto item:recent())if(item.toObject().value("role").toString()=="user")++users;
        return users;
    }
    QString scopeNote() const {
        QString text="NOTEBOOK MEMORY SCOPE: you remember only (1) the last "+QString::number(recentExchanges)+" question and answer exchanges from this notebook ("+QString::number(exchangesKept())+" are available right now)";
        text+=memoryNotes.trimmed().isEmpty()?" and nothing else; you have no notes on other pages. ":" and (2) the short page notes below, which cover at most the last "+QString::number(memoryPages)+" pages and may be out of date. ";
        text+="Anything older, or on a page you have no note for, is not available to you. If the learner refers to something outside this memory, say plainly that your memory only covers the last "+QString::number(recentExchanges)+" exchanges"+(memoryNotes.trimmed().isEmpty()?"":" and the last "+QString::number(memoryPages)+" pages")+", and ask them to show it on the page; never guess or invent earlier content.";
        if(!memoryNotes.trimmed().isEmpty())text+="\nPAGE NOTES (oldest first):\n"+memoryNotes;
        return text;
    }
    static QString messageText(const QJsonObject &item) {
        const auto content=item.value("content");
        if(content.isString())return content.toString();
        QString text;for(auto part:content.toArray())text+=part.toObject().value("text").toString();
        return text;
    }
    // The recent exchanges as the learner saw them: one question and one answer each. The saved
    // history holds the raw replies, where a search or picture is a routing envelope followed by
    // what was delivered; an envelope's own text was then never shown, so it must not be replayed.
    QJsonArray conversation() const {
        static const QRegularExpression delivered("^Delivered on the tablet \\((\\w+)\\): ");
        QJsonArray out;QString shown,envelope;
        auto flush=[&] {
            const QString text=shown.isEmpty()?envelope:shown;
            if(!text.trimmed().isEmpty())out.append(QJsonObject{{"role","assistant"},{"content",text}});
            shown.clear();envelope.clear();
        };
        for(auto value:recent()) {
            const auto item=value.toObject();
            if(item.value("type").toString()=="compaction"){flush();out.append(item);continue;}
            const QString role=item.value("role").toString();
            if(role=="user"){flush();out.append(item);continue;}
            if(role!="assistant")continue; // reasoning and tool records are not part of the conversation
            const QString text=messageText(item);
            const auto match=delivered.match(text);
            if(match.hasMatch()) {
                const QString kind=match.captured(1),body=text.mid(match.capturedLength());
                shown=kind=="search"||kind=="text"?body:"[Shown on the page as a "+(kind=="image"?QString("picture"):kind)+"] "+body;
                continue;
            }
            const auto reply=QJsonDocument::fromJson(text.toUtf8()).object();
            const QString kind=reply.value("kind").toString();
            if(kind.isEmpty())envelope=text;
            else if(kind=="table"||kind=="checklist"||kind=="calendar")
                envelope="[Shown on the page as a "+kind+"] "+QString::fromUtf8(QJsonDocument(reply.value(kind=="calendar"?"calendar":"template").toObject()).toJson(QJsonDocument::Compact));
            else envelope=reply.value("text").toString();
        }
        flush();return out;
    }
    // Every request about a page goes through here, so reading, searching and drawing
    // all know the same background, page notes and conversation.
    void addContext(QJsonObject &payload,const QString &policy) const {
        if(!enabled)return;
        QString instructions=payload.value("instructions").toString();
        if(persona)instructions+=policy+profile;
        instructions+="\n"+scopeNote();
        payload.insert("instructions",instructions);
        QJsonArray input=conversation();
        const auto now=payload.value("input");
        if(now.isString())input.append(QJsonObject{{"role","user"},{"content",now}});
        else for(auto item:now.toArray())input.append(item);
        payload.insert("input",input);
    }
    // A second step for the same question (web search, picture). It gets the page image and the
    // question as written, so "above" or "that table" means the same thing as in the first step.
    void prepareFollowUp(QJsonObject &payload,const QJsonObject &pageImage,const QString &question,const QString &task) const {
        QJsonArray content;
        content.append(QJsonObject{{"type","input_text"},{"text",
            "The notebook page is attached. The learner's latest contribution, transcribed:\n"+question+"\n\n"+task}});
        if(!pageImage.isEmpty())content.append(pageImage);
        payload.insert("input",QJsonArray{QJsonObject{{"role","user"},{"content",content}}});
        payload.insert("instructions",payload.value("instructions").toString()+
            "\nCONTEXT: Use the page, the earlier conversation and any page notes to understand what the learner means, including words like above, earlier or that. "
            "Stay consistent with earlier answers about the learner's own work; if you now recommend something different, say so and why. "
            "Only say that context is missing when it is really in none of these.");
        addContext(payload,"\nBACKGROUND FOR THIS NOTEBOOK:\n");
    }
    void prepare(QJsonObject &payload) const {
        if(!enabled)return;
        addContext(payload,personaPolicy());
        payload.insert("context_management",QJsonArray{QJsonObject{{"type","compaction"},{"compact_threshold",20000}}});
    }
    void commit(const QString &learner,const QString &displayed,const QString &kind) {
        if(!enabled||apiReply.isEmpty())return;
        if(!QDir().mkpath(folder+"/turns"))throw std::runtime_error("Cannot create tutor memory folder");
        QFile::setPermissions(folder,QFileDevice::ReadOwner|QFileDevice::WriteOwner|QFileDevice::ExeOwner);
        QFile::setPermissions(folder+"/turns",QFileDevice::ReadOwner|QFileDevice::WriteOwner|QFileDevice::ExeOwner);
        QString stamp=QDateTime::currentDateTimeUtc().toString(Qt::ISODate);
        if(!settingsFile.isEmpty()&&!QFile::exists(settingsFile)&&QDir().mkpath(QFileInfo(settingsFile).path())) // visible, editable defaults
            diaryPrivateSave(settingsFile,QJsonDocument(QJsonObject{{"memory",true},{"recent_exchanges",recentExchanges},{"memory_pages",memoryPages}}).toJson());
        QJsonArray next=history;
        next.append(QJsonObject{{"role","user"},{"content",stamp+"\n"+learner}});
        next=diaryTutorCarry(next,apiReply);
        if(kind!="text")next.append(QJsonObject{{"role","assistant"},{"content","Delivered on the tablet ("+kind+"): "+displayed}});
        QJsonObject entry{{"time",stamp},{"learner",learner},{"displayed",displayed},{"kind",kind},{"response",apiReply}};
        QString id=QUuid::createUuid().toString(QUuid::WithoutBraces);
        diaryPrivateSave(folder+"/turns/"+id+".json",QJsonDocument(entry).toJson(QJsonDocument::Compact));
        diaryPrivateSave(folder+"/session.json",QJsonDocument(QJsonObject{{"version",1},{"last_turn",id},{"updated",stamp},{"input",next}}).toJson(QJsonDocument::Compact));
        history=next;
    }
};
