#include "../src/log.h"
#include <QTemporaryDir>
#include <cassert>
#include <iostream>
static QByteArray read(const QString &path){QFile f(path);assert(f.open(QIODevice::ReadOnly));return f.readAll();}
int main(){
 assert(diaryLogDays(QJsonObject{})==7);
 assert(diaryLogDays(QJsonObject{{"log_days",3}})==3);
 assert(diaryLogDays(QJsonObject{{"log_days",0}})==0);
 assert(diaryLogDays(QJsonObject{{"log_days",-4}})==0);
 assert(diaryLogDays(QJsonObject{{"log_days",1000}})==90);
 assert(diaryLogDays(QJsonObject{{"log_days","many"}})==7);
 QTemporaryDir temp;const QString dir=temp.path()+"/logs";
 const QDateTime day(QDate(2026,12,24),QTime(23,59,0),QTimeZone::utc());
 diaryAppendLog(dir,day,0,DiaryLogLevel::Info,"off");
 assert(!QDir(dir).exists());
 diaryAppendLog(dir,day,7,DiaryLogLevel::Error,QString::fromUtf8("[reply] Request failed: caf\xc3\xa9\nsecond"));
 diaryAppendLog(dir,day,7,DiaryLogLevel::Info,"[reply] next");
 diaryAppendLog(dir,day,7,DiaryLogLevel::Warning,"[reply] odd");
 const QString first=dir+"/reply-2026-12-24.log";
 assert(read(first)==QByteArray("2026-12-24T23:59:00Z ERROR [reply] Request failed: caf\xc3\xa9 second\n2026-12-24T23:59:00Z INFO [reply] next\n2026-12-24T23:59:00Z WARN [reply] odd\n"));
 assert(read(dir+"/reply.log")==read(first));
 assert(!(QFile::permissions(first)&(QFileDevice::ReadGroup|QFileDevice::ReadOther)));
 // A new day starts a new file and moves the link.
 diaryAppendLog(dir,day.addSecs(120),7,DiaryLogLevel::Info,"new day");
 assert(read(dir+"/reply.log")=="2026-12-25T00:01:00Z INFO new day\n");
 // A full day file stops growing.
 {QFile full(dir+"/reply-2026-12-26.log");assert(full.open(QIODevice::WriteOnly));full.resize(diaryLogMaxBytes);}
 diaryAppendLog(dir,day.addDays(2),7,DiaryLogLevel::Info,"too much");
 assert(QFileInfo(dir+"/reply-2026-12-26.log").size()==diaryLogMaxBytes);
 // Keeping 2 days on the 26th leaves the 25th and 26th, and files that are not ours.
 {QFile other(dir+"/notes.txt");assert(other.open(QIODevice::WriteOnly));}
 diaryPruneLogs(dir,QDate(2026,12,26),2);
 assert(!QFile::exists(first));
 assert(QFile::exists(dir+"/reply-2026-12-25.log"));
 assert(QFile::exists(dir+"/reply-2026-12-26.log"));
 assert(QFile::exists(dir+"/notes.txt"));
 assert(diaryApiErrorLine("anthropic","m",401,QJsonObject{{"type","authentication_error"},{"message","invalid\n\"x-api-key\""}},"req_1")
     =="[reply] API error: provider=anthropic model=m http=401 type=authentication_error request_id=req_1 message=\"invalid 'x-api-key'\"");
 auto masked=diaryApiErrorLine("openai","m",401,QJsonObject{{"code","invalid_api_key"},{"message","Incorrect API key provided: sk-ab***yz."}},"");
 assert(masked.contains("type=invalid_api_key request_id=- ") && masked.contains("sk-[hidden]") && !masked.contains("yz"));
 std::cout<<"Log tests passed\n";
}
