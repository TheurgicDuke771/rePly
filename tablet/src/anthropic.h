#pragma once
#include <QJsonObject>
#include <QJsonArray>
#include <QJsonDocument>
#include <QString>
#include <QStringList>
#include <functional>
#include <stdexcept>

// Claude (Anthropic Messages API) adapter.
//
// The rest of rePly speaks an OpenAI Responses-shaped request/response. This
// header translates in both directions so Claude supports the same features:
//   * web search      -> Anthropic server-side web_search tool, with citations
//                        mapped to Responses-style url_citation annotations
//   * reasoning effort-> output_config.effort (low/medium/high)
//   * streaming       -> Messages SSE events accumulated into a full message,
//                        text deltas forwarded live so ink appears while
//                        Claude is still writing.

// Models that predate the effort parameter / dynamic-filtering web search.
inline bool tomClaudeLegacyModel(const QString &model) {
    return model.startsWith("claude-3") || model.contains("-4-5") || model.contains("-4-1") ||
           model.contains("-4-0") || model=="claude-opus-4" || model=="claude-sonnet-4" || model.contains("-4-2025");
}
// web_search_20260209 (dynamic filtering) is available on Opus/Sonnet/Fable/Mythos
// 4.6+; Haiku and older models use the basic variant.
inline QString tomClaudeWebSearchType(const QString &model) {
    if(model.contains("haiku") || tomClaudeLegacyModel(model)) return "web_search_20250305";
    return "web_search_20260209";
}

// Anthropic structured outputs reject numeric range keywords ("minimum",
// "maximum", ...) with HTTP 400. The app re-validates every range itself, so
// drop them (recursively) from the schema sent to Claude.
inline QJsonValue tomClaudeSchema(const QJsonValue &v) {
    static const QStringList unsupported{"minimum","maximum","exclusiveMinimum","exclusiveMaximum","multipleOf"};
    if(v.isObject()) {
        QJsonObject out;auto o=v.toObject();
        for(auto it=o.begin();it!=o.end();++it)if(!unsupported.contains(it.key()))out.insert(it.key(),tomClaudeSchema(it.value()));
        return out;
    }
    if(v.isArray()) {QJsonArray out;for(auto item:v.toArray())out.append(tomClaudeSchema(item));return out;}
    return v;
}

// Convert our internal Responses-shaped request into Anthropic Messages.
inline QJsonObject tomClaudePayload(const QJsonObject &p) {
    QJsonArray messages;
    auto input=p.value("input");
    QJsonArray items=input.isArray()?input.toArray():QJsonArray{QJsonObject{{"role","user"},{"content",input}}};
    for(auto value:items){auto item=value.toObject();QString role=item.value("role").toString();
        if(role!="user"&&role!="assistant")continue;
        QJsonArray content;auto raw=item.value("content");
        if(raw.isString())content.append(QJsonObject{{"type","text"},{"text",raw.toString()}});
        else for(auto cv:raw.toArray()){auto c=cv.toObject();auto type=c.value("type").toString();
            if(type=="input_text"||type=="output_text")content.append(QJsonObject{{"type","text"},{"text",c.value("text")}});
            else if(type=="input_image") {QString url=c.value("image_url").toString(),prefix="data:image/png;base64,";
                if(!url.startsWith(prefix))throw std::runtime_error("Unsupported Claude image format");
                content.append(QJsonObject{{"type","image"},{"source",QJsonObject{{"type","base64"},{"media_type","image/png"},{"data",url.mid(prefix.size())}}}});
            }
        }
        if(!content.isEmpty())messages.append(QJsonObject{{"role",role},{"content",content}});
    }
    // Notebook-agent mode replays saved history with every request, and OpenAI's
    // server-side compaction setting does not exist for Claude, so bound it here
    // (recent_exchanges allows 100 exchanges of two messages, plus the request itself):
    // keep the newest messages (the last one is the current request with the page
    // image) and make sure the conversation still starts with a user message.
    constexpr int maxMessages=201;
    while(messages.size()>maxMessages)messages.removeFirst();
    while(messages.size()>1&&messages.first().toObject().value("role").toString()!="user")messages.removeFirst();

    const QString model=p.value("model").toString();
    QString system=p.value("instructions").toString();
    QJsonObject outputConfig;
    auto schema=p.value("text").toObject().value("format").toObject().value("schema").toObject();
    if(!schema.isEmpty())outputConfig.insert("format",QJsonObject{{"type","json_schema"},{"schema",tomClaudeSchema(schema)}});

    // Reasoning effort. Current Claude models think adaptively by default;
    // effort controls how much. Older models reject the parameter.
    QString effort=p.value("reasoning").toObject().value("effort").toString();
    // rePly defaults to medium; "minimal" (OpenAI-only) maps to low.
    if(effort.isEmpty())effort="medium";
    if(effort=="minimal")effort="low";
    if((effort=="low"||effort=="medium"||effort=="high") && !tomClaudeLegacyModel(model))
        outputConfig.insert("effort",effort);

    // Thinking spends output tokens; leave headroom above the visible answer.
    int maxTokens=p.value("max_output_tokens").toInt(8192);
    if(effort=="high")maxTokens=qMax(maxTokens,32000);
    else if(effort=="medium")maxTokens=qMax(maxTokens,16000);

    // Tools: translate the Responses web_search tool to Anthropic's server tool.
    QJsonArray tools;bool search=false;
    for(auto tv:p.value("tools").toArray()) {
        auto t=tv.toObject();
        if(t.value("type").toString()=="web_search") {
            tools.append(QJsonObject{{"type",tomClaudeWebSearchType(model)},{"name","web_search"},{"max_uses",5}});
            search=true;
        }
    }
    QJsonObject result{{"model",model},{"max_tokens",maxTokens},{"messages",messages}};
    if(!tools.isEmpty()) {
        result.insert("tools",tools);
        // Forced tool_choice ("any") is rejected by current models; steer via the prompt.
        if(p.value("tool_choice").toString()=="required" && search)
            system+="\nYou must call the web_search tool at least once before answering. Never answer from memory alone.";
    }
    if(!system.isEmpty())result.insert("system",system);
    if(!outputConfig.isEmpty())result.insert("output_config",outputConfig);
    return result;
}

// Number of Unicode code points (the Responses API annotation index unit).
inline int tomCodePoints(const QString &s) {return int(s.toUcs4().size());}

// Normalize an Anthropic message into the Responses shape the app consumes.
inline QJsonObject tomClaudeResponse(const QJsonObject &p) {
    const QString stop=p.value("stop_reason").toString();
    if(stop=="refusal")throw std::runtime_error("Claude declined this request");
    if(stop=="max_tokens")throw std::runtime_error("Claude answer hit the length limit; ask a narrower question or lower reasoning effort");
    if(stop=="pause_turn")throw std::runtime_error("Claude web search took too many steps; please retry");
    if(stop!="end_turn")throw std::runtime_error("Claude response incomplete or refused; retry with a shorter request");

    QString text;QJsonArray annotations;QJsonArray output;
    bool searchCalled=false,searchOk=false;
    for(auto v:p.value("content").toArray()){
        auto c=v.toObject();auto type=c.value("type").toString();
        if(type=="server_tool_use" && c.value("name").toString()=="web_search")searchCalled=true;
        else if(type=="web_search_tool_result") {
            // Success: content is an array of results. Error: an object with error_code.
            if(c.value("content").isArray())searchOk=true;
            // Text before a search result is narration ("Let me search..."), not the answer.
            text.clear();annotations=QJsonArray();
        } else if(type=="text") {
            text+=c.value("text").toString();
            int at=tomCodePoints(text);
            for(auto cv:c.value("citations").toArray()) {
                auto cite=cv.toObject();
                if(cite.value("type").toString()!="web_search_result_location")continue;
                // Point-insert the marker at the end of the cited text span.
                annotations.append(QJsonObject{{"type","url_citation"},{"url",cite.value("url")},{"title",cite.value("title")},
                    {"start_index",at},{"end_index",at}});
            }
        }
    }
    if(text.trimmed().isEmpty())throw std::runtime_error("Claude returned no answer");
    if(searchCalled)output.append(QJsonObject{{"type","web_search_call"},{"status",searchOk?"completed":"failed"}});
    QJsonObject content{{"type","output_text"},{"text",text}};
    if(!annotations.isEmpty())content.insert("annotations",annotations);
    output.append(QJsonObject{{"type","message"},{"role","assistant"},{"content",QJsonArray{content}}});
    return {{"status","completed"},{"usage",p.value("usage")},{"output",output}};
}

// Accumulates a streamed Messages response (SSE "data:" JSON events) into the
// same message object a non-streaming request returns.
class TomClaudeStream {
    QJsonArray blocks;QJsonObject message;QJsonObject usage;
public:
    QJsonObject completed;bool failed=false;
    void event(const QJsonObject &e,const std::function<void(const QString&)> &delta) {
        const QString type=e.value("type").toString();
        if(type=="message_start") {
            message=e.value("message").toObject();usage=message.value("usage").toObject();blocks=QJsonArray();
        } else if(type=="content_block_start") {
            int index=e.value("index").toInt(-1);
            if(index<0||index>4096)throw std::runtime_error("Invalid Claude stream block");
            while(blocks.size()<=index)blocks.append(QJsonObject());
            blocks[index]=e.value("content_block").toObject();
        } else if(type=="content_block_delta") {
            int index=e.value("index").toInt(-1);
            if(index<0||index>=blocks.size())throw std::runtime_error("Invalid Claude stream delta");
            auto block=blocks[index].toObject();auto d=e.value("delta").toObject();auto dt=d.value("type").toString();
            if(dt=="text_delta") {
                QString piece=d.value("text").toString();
                block.insert("text",block.value("text").toString()+piece);
                blocks[index]=block;
                if(!piece.isEmpty())delta(piece);
                return;
            }
            if(dt=="citations_delta") {
                auto list=block.value("citations").toArray();list.append(d.value("citation"));block.insert("citations",list);
            } else if(dt=="input_json_delta") {
                block.insert("partial_json",block.value("partial_json").toString()+d.value("partial_json").toString());
            } // thinking_delta / signature_delta: reasoning is not shown on paper.
            blocks[index]=block;
        } else if(type=="message_delta") {
            auto d=e.value("delta").toObject();
            for(auto it=d.begin();it!=d.end();++it)message.insert(it.key(),it.value());
            auto u=e.value("usage").toObject();for(auto it=u.begin();it!=u.end();++it)usage.insert(it.key(),it.value());
        } else if(type=="message_stop") {
            message.insert("content",blocks);message.insert("usage",usage);completed=message;
        } else if(type=="error") failed=true;
        // ping and content_block_stop carry nothing we need.
    }
};
