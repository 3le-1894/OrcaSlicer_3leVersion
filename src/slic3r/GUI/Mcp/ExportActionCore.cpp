#include "ExportActionCore.hpp"
#include "McpArguments.hpp"
#include <charconv>
#include <stdexcept>
namespace Slic3r { namespace GUI { namespace Mcp {
using nlohmann::json;
namespace {
bool terminal(const ExportResult& r) { return r.state!="queued" && r.state!="running"; }
bool same(const ExportContext& a,const ExportContext& b) {
    return a.revision==b.revision && a.run==b.run && a.plate==b.plate && a.format==b.format;
}
json schema(json props,json required) { return {{"type","object"},{"properties",props},{"required",required},{"additionalProperties",false}}; }
}
void ExportArtifact::capture(ExportContext c,std::string f,std::string source) {
    clear();
    if(!c.run || !c.revision || c.plate<1) return;
    const auto before=export_file_stamp(source);const auto digest=export_digest(source);const auto after=export_file_stamp(source);
    if(before!=after) throw std::runtime_error("slice_file_changed_during_capture");
    m_context=std::move(c);m_fingerprint=std::move(f);m_source=std::move(source);m_stamp=after;m_digest=digest;
}
bool ExportArtifact::current(const ExportContext& c,const std::string& fingerprint,const std::string& source) const {
    return m_context.run && same(c,m_context) && fingerprint==m_fingerprint && source==m_source && export_file_stamp(source)==m_stamp;
}
std::optional<uint16_t> ExportActionCore::requested_port(const char* value) {
    if(!value) return {};
    const std::string text(value);unsigned port=0;
    const auto r=std::from_chars(text.data(),text.data()+text.size(),port);
    if(text.empty() || r.ec!=std::errc() || r.ptr!=text.data()+text.size() || !port || port>65535)
        throw std::invalid_argument("ORCA_MCP_EXPORT_PORT must be an integer from 1 to 65535");
    return uint16_t(port);
}
ExportActionCore::ExportActionCore(std::string session):m_session(std::move(session)) {
    auto add=[this](const char* key,const char* description,json input,bool read) {
        NativeCommand c;c.key=key;c.description=description;c.input_schema=std::move(input);
        c.listed=c.inline_call=c.idempotent=true;c.journal=false;c.read_only=read;c.guard=read?GuardClass::Inspect:GuardClass::Mutate;m_catalog.add(std::move(c));
    };
    const json str={{"type","string"}};
    add("slice_export_context","Read eligibility for exporting the current completed MCP-owned slice; no slicing or selection changes.",schema(json::object(),json::array()),true);
    add("slice_export","Queue a new file beneath the configured export folder. Reuse the exact request_id after disconnects; poll its receipt.",
        schema({{"request_id",str},{"context",str},{"filename",str}}, {"request_id","context","filename"}),false);
    add("slice_export_status","Read this session's export receipt. A path and digest appear only after verified no-overwrite publication.",schema({{"job",str}},{"job"}),true);
    m_catalog.seal();
}
std::string ExportActionCore::token(const ExportContext& c) const {
    return m_session+":"+std::to_string(c.revision)+":"+std::to_string(c.run)+":"+std::to_string(c.plate)+":"+c.format;
}
json ExportActionCore::envelope(const Job& j) const {
    json out={{"job",j.request.id},{"state",j.result.state},{"code",j.result.code},{"terminal",terminal(j.result)},{"plate",j.request.context.plate}};
    if(j.result.state=="succeeded") {out["path"]=j.result.path;out["bytes"]=j.result.digest.bytes;out["sha256"]=j.result.digest.sha256;}
    return out;
}
void ExportActionCore::expire(Clock::time_point now) {
    for(auto& row:m_jobs) if(row.second.result.state=="queued" && now-row.second.queued>=std::chrono::seconds(10))
        row.second.result={"rejected","queue_expired_not_started",{}, {}};
}
ToolResult ExportActionCore::call(const NativeCommand& requested,const json& args,const json&) {
    const auto* c=m_catalog.find(requested.key);if(!c) return ToolResult::error("Tool unavailable in export endpoint");
    if(auto err=validate_arguments(c->input_schema,args);!err.empty()) return ToolResult::error(err);
    for(const char* key:{"request_id","job","context","filename"}) if(args.contains(key)) {
        const auto& s=args.at(key).get_ref<const std::string&>();
        if(s.empty() || s.size()>(std::string(key)=="context"?256u:100u) || s.find('\0')!=std::string::npos) return ToolResult::error("Export argument exceeds limits");
    }
    std::lock_guard<std::mutex> lock(m_mutex);const auto now=Clock::now();expire(now);
    if(m_stopped) return ToolResult::error("Export endpoint stopped; inspect any started work before retry");
    if(c->key=="slice_export_status") {
        auto it=m_jobs.find(args.at("job").get<std::string>());return it==m_jobs.end()?ToolResult::error("No export owned by this session"):ToolResult::ok(envelope(it->second));
    }
    if(c->key=="slice_export") {
        auto it=m_jobs.find(args.at("request_id").get<std::string>());if(it!=m_jobs.end()) {
            if(it->second.arguments!=args) return ToolResult::error("request_id already names a different export");
            return ToolResult::ok(envelope(it->second));
        }
    }
    if(!m_valid || now<m_captured || now-m_captured>std::chrono::seconds(5)) return ToolResult::error("Export context unavailable or stale");
    if(c->key=="slice_export_context") return ToolResult::ok({{"context",token(m_context)},{"plate",m_context.plate},{"format",m_context.format},{"ready",m_context.refusal.empty()},{"refusal",m_context.refusal},{"selected_plate_only",true}});
    if(args.at("context")!=token(m_context)) return ToolResult::error("Export context changed; nothing queued");
    if(!m_context.refusal.empty()) return ToolResult::error("Slice is not exportable",{{"code",m_context.refusal}});
    for(const auto& row:m_jobs) {
        if(!terminal(row.second.result)) return ToolResult::error("An export is already pending");
        if(row.second.result.state=="indeterminate") return ToolResult::error("Inspect native state and restart export endpoint before more exports");
    }
    if(m_jobs.size()>=64) return ToolResult::error("Export session limit reached; receipts retained for duplicate protection");
    std::string filename;
    try {filename=export_filename(args.at("filename"),m_context.format);} catch(...) {return ToolResult::error("Invalid export filename");}
    const std::string id=args.at("request_id");Job j{{id,m_context,filename},args,{},now};
    return ToolResult::ok(envelope(m_jobs.emplace(id,std::move(j)).first->second));
}
void ExportActionCore::publish(ExportContext c,Clock::time_point now) {
    std::lock_guard<std::mutex> lock(m_mutex);if(!m_stopped){m_context=std::move(c);m_captured=now;m_valid=true;expire(now);}
}
void ExportActionCore::invalidate(Clock::time_point now) {std::lock_guard<std::mutex> lock(m_mutex);m_valid=false;expire(now);}
void ExportActionCore::stop() {
    std::lock_guard<std::mutex> lock(m_mutex);m_stopped=true;m_valid=false;
    for(auto& row:m_jobs) if(!terminal(row.second.result)) row.second.result={row.second.result.state=="queued"?"rejected":"indeterminate","endpoint_stopped",{}, {}};
}
std::optional<ExportActionCore::Start> ExportActionCore::take_start(Clock::time_point now) {
    std::lock_guard<std::mutex> lock(m_mutex);expire(now);
    if(m_stopped || !m_valid || now<m_captured || now-m_captured>std::chrono::seconds(5)) return {};
    for(auto& row:m_jobs) if(row.second.result.state=="queued") {
        auto& j=row.second;
        if(!same(j.request.context,m_context) || !m_context.refusal.empty()) {j.result={"rejected","context_changed_before_start",{}, {}};continue;}
        j.result.state="running";return j.request;
    }
    return {};
}
void ExportActionCore::update(const std::string& id,ExportResult result) {
    std::lock_guard<std::mutex> lock(m_mutex);auto it=m_jobs.find(id);
    if(!m_stopped && it!=m_jobs.end() && !terminal(it->second.result)) it->second.result=std::move(result);
}
}}}
