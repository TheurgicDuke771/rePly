#include "../src/tutor.h"
#include <QTemporaryDir>
#include <cassert>
#include <iostream>
int main(){
 QTemporaryDir d;QString cfg=d.path()+"/cfg",state=d.path()+"/state";QDir().mkpath(cfg);
 DiaryTutorSession absent(cfg,state);assert(!absent.enabled);
 diaryPrivateSave(cfg+"/tutor-context.md","Teach the learner one question at a time.");
 DiaryTutorSession tutor(cfg,state);assert(tutor.enabled&&tutor.history.empty());
 QJsonObject p{{"instructions","base"},{"input",QJsonArray{QJsonObject{{"role","user"},{"content","image placeholder"}}}}};tutor.prepare(p);
 assert(p["instructions"].toString().contains("Teach the learner"));assert(p["context_management"].toArray()[0].toObject()["compact_threshold"].toInt()==20000);
 tutor.apiReply=QJsonObject{{"output",QJsonArray{QJsonObject{{"type","message"},{"role","assistant"},{"content",QJsonArray{QJsonObject{{"type","output_text"},{"text","One question"}}}}}}}};
 tutor.commit("My answer","One question","text");
 DiaryTutorSession reopened(cfg,state);assert(reopened.history.size()==2);assert(reopened.history[0].toObject()["content"].toString().contains("My answer"));
 QJsonObject opaque{{"type","compaction"},{"encrypted_content","untouched"},{"unknown_field",42}};
 auto next=diaryTutorCarry(reopened.history,QJsonObject{{"output",QJsonArray{opaque,QJsonObject{{"type","message"}}}}});
 assert(next.size()==2&&next[0].toObject()==opaque);
 diaryPrivateSave(state+"/session.json","broken");bool failed=false;try{DiaryTutorSession invalid(cfg,state);}catch(...){failed=true;}assert(failed);
 QFile f(state+"/session.json");assert(f.open(QIODevice::ReadOnly)&&f.readAll()=="broken");
 // Each notebook gets its own memory folder automatically; an old agents.json mapping is adopted once.
 QString nbState=d.path()+"/routed";
 diaryPrivateSave(cfg+"/agents.json",R"({"physics-id":"physics","personal-id":"personal"})");
 for(auto name:{"physics","personal"}){QDir().mkpath(cfg+"/agents/"+name);diaryPrivateSave(cfg+"/agents/"+name+"/tutor-context.md",QByteArray(name));}
 QDir().mkpath(nbState+"/agents/physics/turns");diaryPrivateSave(nbState+"/agents/physics/session.json",R"({"version":1,"input":[{"role":"user","content":"old question"},{"role":"assistant","content":"old answer"}]})");
 DiaryTutorSession physics(cfg,nbState,"physics-id"),personal(cfg,nbState,"personal-id"),fresh(cfg,nbState,"fresh-id");
 assert(physics.enabled&&physics.persona&&physics.profile=="physics"&&physics.history.size()==2); // adopted context and history
 assert(personal.enabled&&personal.persona&&personal.history.empty());
 assert(fresh.enabled&&!fresh.persona&&fresh.history.empty()); // memory is on for every notebook, without a tutor persona
 physics.apiReply=tutor.apiReply;physics.commit("physics only","question","text");
 fresh.apiReply=tutor.apiReply;fresh.commit("fresh only","question","text");
 assert(QFile::exists(nbState+"/notebooks/physics-id/recent/session.json")&&QFile::exists(nbState+"/notebooks/fresh-id/recent/session.json"));
 assert(QFile::exists(cfg+"/notebooks/fresh-id/agent.json")&&QFile::exists(cfg+"/notebooks/physics-id/context.md"));
 DiaryTutorSession physicsAgain(cfg,nbState,"physics-id"),personalAgain(cfg,nbState,"personal-id"),freshAgain(cfg,nbState,"fresh-id");
 assert(physicsAgain.history.size()==4&&personalAgain.history.empty()&&freshAgain.history.size()==2);
 assert(physicsAgain.profile=="physics"&&personalAgain.profile=="personal");
 assert(freshAgain.history[0].toObject()["content"].toString().contains("fresh only")&&!physicsAgain.history[0].toObject()["content"].toString().contains("fresh only"));
 // The model is told exactly how far its memory reaches.
 QJsonObject fp{{"instructions","base"},{"input",QJsonArray{QJsonObject{{"role","user"},{"content","now"}}}}};freshAgain.prepare(fp);
 auto instr=fp["instructions"].toString();assert(instr.contains("NOTEBOOK MEMORY SCOPE")&&instr.contains("last 20")&&instr.contains("no notes on other pages")&&!instr.contains("PERSONAL NOTEBOOK ASSISTANT MODE"));
 // Recent history is bounded by exchanges, not messages.
 QDir().mkpath(cfg+"/notebooks/small");diaryPrivateSave(cfg+"/notebooks/small/agent.json",R"({"recent_exchanges":2,"memory_pages":10})");
 DiaryTutorSession small(cfg,nbState,"small");
 for(int i=0;i<5;++i){small.history.append(QJsonObject{{"role","user"},{"content",QString("q%1").arg(i)}});small.history.append(QJsonObject{{"role","assistant"},{"content",QString("a%1").arg(i)}});}
 auto kept=small.recent();assert(kept.size()==4&&kept[0].toObject()["content"]=="q3"&&small.exchangesKept()==2);assert(small.scopeNote().contains("last 2 question")&&small.scopeNote().contains("2 are available"));
 // Page notes appear with their own page limit.
 QDir().mkpath(nbState+"/notebooks/small/memories");diaryPrivateSave(nbState+"/notebooks/small/memories/p1.md","Page 3: a circuit diagram");
 DiaryTutorSession noted(cfg,nbState,"small");assert(noted.scopeNote().contains("PAGE NOTES")&&noted.scopeNote().contains("Page 3: a circuit diagram")&&noted.scopeNote().contains("last 10 pages"));
 // The page-reading window defaults to the notebook's last pages; agent.json can ask for the pages ending at the current one.
 QDir().mkpath(cfg+"/notebooks/cur");diaryPrivateSave(cfg+"/notebooks/cur/agent.json",R"({"memory_window":"current"})");
 DiaryTutorSession cur(cfg,nbState,"cur");assert(cur.memoryWindowCurrent&&!freshAgain.memoryWindowCurrent&&!small.memoryWindowCurrent);
 // Memory can be switched off per notebook; ids and agent names are validated.
 QDir().mkpath(cfg+"/notebooks/off");diaryPrivateSave(cfg+"/notebooks/off/agent.json",R"({"memory":false})");
 DiaryTutorSession off(cfg,nbState,"off");assert(!off.enabled);
 DiaryTutorSession none(cfg,nbState,QString(""));assert(!none.enabled);
 for(auto bad:{"../x","a/b","with space"}){failed=false;try{DiaryTutorSession b(cfg,state,bad);}catch(...){failed=true;}assert(failed);}
 diaryPrivateSave(cfg+"/agents.json",R"({"bad":"../physics"})");
 failed=false;try{DiaryTutorSession bad(cfg,state,"bad");}catch(...){failed=true;}assert(failed);
 std::cout<<"Tutor persistence and compaction tests passed\n";
}
