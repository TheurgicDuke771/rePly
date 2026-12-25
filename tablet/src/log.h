#pragma once
#include <QDate>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMutex>
#include <QRegularExpression>
#include <QString>
#include <QTimeZone>
#include <QtGlobal>
#include <algorithm>
#include <cmath>

// rePly's own log files, kept across reboots: one reply-YYYY-MM-DD.log per day,
// plus a reply.log link to the newest one for "tail -F". Every line also goes to
// the journal as before. Logging never throws: a full disk must not stop an answer.
constexpr qint64 diaryLogMaxBytes=5*1024*1024; // per day

// Error: something the user asked for did not happen. Warning: a detail worth a look
// that does not itself end the request. Info: normal progress, and what the user cancelled.
enum class DiaryLogLevel { Info, Warning, Error };

// Days to keep, today included, from config.json "log_days": default 7, 0 turns the files off.
inline int diaryLogDays(const QJsonObject &config) {
    const double value=config.value("log_days").toDouble(7);
    return std::isfinite(value) ? int(std::clamp(value,0.0,90.0)) : 7;
}
inline void diaryPruneLogs(const QString &dir,const QDate &today,int days) {
    for(const auto &name:QDir(dir).entryList({"reply-*.log"},QDir::Files|QDir::NoSymLinks)) {
        const auto date=QDate::fromString(name.mid(6,10),"yyyy-MM-dd");
        if(date.isValid() && date<=today.addDays(-days))QFile::remove(dir+"/"+name);
    }
}
inline void diaryAppendLog(const QString &dir,const QDateTime &now,int days,DiaryLogLevel level,QString text) {
    if(days<=0)return;
    const auto privateFile=QFileDevice::ReadOwner|QFileDevice::WriteOwner;
    if(!QDir().mkpath(dir))return;
    const QString name="reply-"+now.date().toString("yyyy-MM-dd")+".log", path=dir+"/"+name;
    QFile file(path);
    const bool created=!file.exists();
    if(file.size()>=diaryLogMaxBytes || !file.open(QIODevice::WriteOnly|QIODevice::Append))return;
    if(created) {
        // Lines can quote page notes, so only the owner may read them.
        file.setPermissions(privateFile);
        QFile::setPermissions(dir,privateFile|QFileDevice::ExeOwner);
    }
    text.replace('\n',' ').replace('\r',' ');
    // Fixed-offset form, so the time always carries its UTC offset (Z for UTC).
    file.write((now.toOffsetFromUtc(now.offsetFromUtc()).toString(Qt::ISODate)+(level==DiaryLogLevel::Error?" ERROR ":level==DiaryLogLevel::Warning?" WARN ":" INFO ")+text+"\n").toUtf8());
    file.close();
    const QString link=dir+"/reply.log";
    if(QFileInfo(link).symLinkTarget()!=QFileInfo(path).absoluteFilePath()){QFile::remove(link);QFile::link(name,link);}
}
inline void diaryLog(DiaryLogLevel level,const QString &text) {
    if(level==DiaryLogLevel::Error)qCritical("%s",qUtf8Printable(text));
    else if(level==DiaryLogLevel::Warning)qWarning("%s",qUtf8Printable(text));
    else qInfo("%s",qUtf8Printable(text));
    static QMutex mutex;static QDate prunedOn;static int prunedDays=-1;
    QMutexLocker lock(&mutex);
    QFile file("/home/root/.config/reply/config.json");
    const auto config=file.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(file.readAll()).object() : QJsonObject{};
    const int days=diaryLogDays(config);
    // The tablet clock falls back to UTC after a reboot; the configured timezone does not.
    const QTimeZone zone(config.value("timezone").toString("UTC").toUtf8());
    const auto now=QDateTime::currentDateTimeUtc().toTimeZone(zone.isValid()?zone:QTimeZone::utc());
    const QString dir="/home/root/.local/share/reply/logs";
    if(now.date()!=prunedOn || days!=prunedDays){diaryPruneLogs(dir,now.date(),days);prunedOn=now.date();prunedDays=days;}
    diaryAppendLog(dir,now,days,level,text);
}
template<typename... Args> void replyInfo(const char *format,Args... args) { diaryLog(DiaryLogLevel::Info,QString::asprintf(format,args...)); }
template<typename... Args> void replyWarning(const char *format,Args... args) { diaryLog(DiaryLogLevel::Warning,QString::asprintf(format,args...)); }
template<typename... Args> void replyError(const char *format,Args... args) { diaryLog(DiaryLogLevel::Error,QString::asprintf(format,args...)); }

// One line with what the provider said about a failed request. "error" is the
// provider's error object, or empty when no HTTP answer arrived.
inline QString diaryApiErrorLine(const QString &provider,const QString &model,int code,
                                 const QJsonObject &error,const QString &requestId) {
    // OpenAI echoes part of a rejected key in its message.
    static const QRegularExpression key("sk-[^\\s\"',]+");
    QString text=error.value("message").toString().simplified();
    text.replace(key,"sk-[hidden]").replace('"','\'');
    QString type=error.value("type").toString();
    if(type.isEmpty())type=error.value("code").toString("unknown");
    return QString("[reply] API error: provider=%1 model=%2 http=%3 type=%4 request_id=%5 message=\"%6\"")
        .arg(provider,model,QString::number(code),type,requestId.isEmpty()?QString("-"):requestId,text.left(500));
}
