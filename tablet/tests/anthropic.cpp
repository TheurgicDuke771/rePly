#include "../src/anthropic.h"
#include "../src/stream.h"
#include "../src/response.h"
#include "../src/webanswer.h"
#include <cassert>
#include <iostream>
static QByteArray sse(const QJsonObject &o){return "event: "+o.value("type").toString().toUtf8()+"\ndata: "+QJsonDocument(o).toJson(QJsonDocument::Compact)+"\n\n";}
int main(){
 // Basic translation (unchanged behaviour).
 QJsonObject p{{"model","claude-test"},{"store",false},{"instructions","Tutor"},{"max_output_tokens",100},{"input",QJsonArray{QJsonObject{{"role","user"},{"content",QJsonArray{QJsonObject{{"type","input_text"},{"text","read"}},QJsonObject{{"type","input_image"},{"image_url","data:image/png;base64,YWJj"}}}}}}},{"text",QJsonObject{{"format",QJsonObject{{"schema",QJsonObject{{"type","object"}}}}}}}};
 auto c=tomClaudePayload(p);assert(!c.contains("store")&&!c.contains("reasoning"));assert(c["system"]=="Tutor");assert(c["messages"].toArray()[0].toObject()["content"].toArray()[1].toObject()["source"].toObject()["data"]=="YWJj");assert(c.contains("output_config"));
 assert(c["output_config"].toObject()["effort"]=="medium");
 auto r=tomClaudeResponse(QJsonObject{{"stop_reason","end_turn"},{"content",QJsonArray{QJsonObject{{"type","text"},{"text","answer"}}}}});assert(responseText(r)=="answer");
 bool rejected=false;try{tomClaudeResponse(QJsonObject{{"stop_reason","max_tokens"}});}catch(...){rejected=true;}assert(rejected);

 // Reasoning effort -> output_config.effort, with token headroom; legacy models skip it.
 p.insert("model","claude-haiku-5-5");p.insert("reasoning",QJsonObject{{"effort","high"}});
 c=tomClaudePayload(p);assert(c["output_config"].toObject()["effort"]=="high");assert(c["max_tokens"].toInt()>=32000);
 assert(c["output_config"].toObject().contains("format"));
 p.insert("model","claude-haiku-4-5");c=tomClaudePayload(p);assert(!c["output_config"].toObject().contains("effort"));

 // Notebook-agent history is bounded: newest messages kept, current request (with image) last, first message is a user turn.
 {QJsonArray history;
  for(int i=0;i<270;++i)history.append(QJsonObject{{"role",i%2?"assistant":"user"},{"content",QString("turn %1").arg(i)}});
  history.append(QJsonObject{{"role","user"},{"content",QJsonArray{QJsonObject{{"type","input_text"},{"text","now"}},QJsonObject{{"type","input_image"},{"image_url","data:image/png;base64,YWJj"}}}}});
  QJsonObject q=p;q.insert("input",history);
  auto m=tomClaudePayload(q)["messages"].toArray();
  assert(m.size()<=201&&m.size()>=2);
  assert(m.first().toObject()["role"]=="user");
  auto lastContent=m.last().toObject()["content"].toArray();assert(lastContent.size()==2&&lastContent[1].toObject()["type"]=="image");
  // Short histories are untouched.
  QJsonObject small=p;small.insert("input",QJsonArray{history[0],history[1],history.last()});
  assert(tomClaudePayload(small)["messages"].toArray().size()==3);}

 // Anthropic rejects numeric range keywords in structured-output schemas (HTTP 400); they must be stripped, nested too.
 {QJsonObject num{{"type","integer"},{"minimum",1},{"maximum",10}};
  QJsonObject nested{{"type","object"},{"properties",QJsonObject{{"n",num},{"rows",QJsonObject{{"type","array"},{"items",QJsonObject{{"type","number"},{"exclusiveMinimum",0},{"multipleOf",2}}}}}}}};
  QJsonObject q=p;q.insert("text",QJsonObject{{"format",QJsonObject{{"schema",nested}}}});
  auto out=tomClaudePayload(q)["output_config"].toObject()["format"].toObject()["schema"].toObject();
  auto n=out["properties"].toObject()["n"].toObject();assert(n["type"]=="integer"&&!n.contains("minimum")&&!n.contains("maximum"));
  auto item=out["properties"].toObject()["rows"].toObject()["items"].toObject();assert(item["type"]=="number"&&!item.contains("exclusiveMinimum")&&!item.contains("multipleOf"));}

 // Web search payload -> server tool, no forced tool_choice.
 auto search=diarySearchPayload("Who won yesterday?","claude-opus-5-5","UTC");
 auto cs=tomClaudePayload(search);
 auto tool=cs["tools"].toArray()[0].toObject();
 assert(tool["type"]=="web_search_20260209"&&tool["name"]=="web_search");
 assert(!cs.contains("tool_choice"));assert(cs["system"].toString().contains("must call the web_search tool"));
 assert(cs["messages"].toArray()[0].toObject()["content"].toArray()[0].toObject()["text"]=="Who won yesterday?");
 search.insert("model","claude-haiku-5-5");assert(tomClaudePayload(search)["tools"].toArray()[0].toObject()["type"]=="web_search_20250305");

 // Search response -> Responses shape that parseDiarySearch understands.
 QJsonObject claudeSearch{{"stop_reason","end_turn"},{"content",QJsonArray{
   QJsonObject{{"type","text"},{"text","Let me search."}},
   QJsonObject{{"type","server_tool_use"},{"id","s1"},{"name","web_search"},{"input",QJsonObject{{"query","x"}}}},
   QJsonObject{{"type","web_search_tool_result"},{"tool_use_id","s1"},{"content",QJsonArray{QJsonObject{{"type","web_search_result"},{"url","https://example.com/a"},{"title","A"}}}}},
   QJsonObject{{"type","text"},{"text","Team Ünited won"},{"citations",QJsonArray{QJsonObject{{"type","web_search_result_location"},{"url","https://example.com/a"},{"title","A"},{"cited_text","..."}}}}},
   QJsonObject{{"type","text"},{"text"," 2-1."}}}}};
 auto web=parseDiarySearch(tomClaudeResponse(claudeSearch));
 assert(web.text=="Team Ünited won [1] 2-1.");assert(web.sources.size()==1&&web.sources[0].url=="https://example.com/a");
 bool noSearch=false;try{parseDiarySearch(tomClaudeResponse(QJsonObject{{"stop_reason","end_turn"},{"content",QJsonArray{QJsonObject{{"type","text"},{"text","guess"}}}}}));}catch(...){noSearch=true;}assert(noSearch);

 // Streaming: events split at arbitrary byte boundaries, deltas forwarded live.
 QByteArray stream=sse(QJsonObject{{"type","message_start"},{"message",QJsonObject{{"id","m"},{"type","message"},{"role","assistant"},{"content",QJsonArray{}},{"usage",QJsonObject{{"input_tokens",5}}}}}})
  +sse(QJsonObject{{"type","content_block_start"},{"index",0},{"content_block",QJsonObject{{"type","thinking"},{"thinking",""}}}})
  +sse(QJsonObject{{"type","content_block_delta"},{"index",0},{"delta",QJsonObject{{"type","signature_delta"},{"signature","x"}}}})
  +sse(QJsonObject{{"type","content_block_stop"},{"index",0}})
  +"event: ping\ndata: {\"type\":\"ping\"}\n\n"
  +sse(QJsonObject{{"type","content_block_start"},{"index",1},{"content_block",QJsonObject{{"type","text"},{"text",""}}}})
  +sse(QJsonObject{{"type","content_block_delta"},{"index",1},{"delta",QJsonObject{{"type","text_delta"},{"text","{\"kind\":\"text\",\"text\":\"Hel"}}}})
  +sse(QJsonObject{{"type","content_block_delta"},{"index",1},{"delta",QJsonObject{{"type","text_delta"},{"text","lo é\"}"}}}})
  +sse(QJsonObject{{"type","content_block_stop"},{"index",1}})
  +sse(QJsonObject{{"type","message_delta"},{"delta",QJsonObject{{"stop_reason","end_turn"}}},{"usage",QJsonObject{{"output_tokens",9}}}})
  +sse(QJsonObject{{"type","message_stop"}});
 DiaryEventStream parser;parser.anthropic=true;QString live;
 for(int i=0;i<stream.size();i+=7)parser.feed(stream.mid(i,7),[&](const QString &d){live+=d;});
 assert(live=="{\"kind\":\"text\",\"text\":\"Hello é\"}");assert(!parser.failed);
 auto streamed=tomClaudeResponse(parser.completed);assert(responseText(streamed)==live);
 assert(streamed["usage"].toObject()["output_tokens"].toInt()==9&&streamed["usage"].toObject()["input_tokens"].toInt()==5);

 DiaryEventStream bad;bad.anthropic=true;bad.feed(sse(QJsonObject{{"type","error"},{"error",QJsonObject{{"type","overloaded_error"}}}}),[](const QString&){});
 assert(bad.failed&&bad.completed.isEmpty());
 std::cout<<"Claude payload, effort, web search, streaming and completion normalization passed\n";
}
