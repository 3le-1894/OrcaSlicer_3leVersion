#include "ProcessActionCore.hpp"
#include "McpArguments.hpp"
#include <algorithm>
#include <charconv>
#include <cmath>
#include <set>
#include <stdexcept>

namespace Slic3r { namespace GUI { namespace Mcp {
using nlohmann::json;
const std::vector<std::string>& process_edit_keys()
{
    static const std::vector<std::string> keys {"layer_height", "wall_loops", "top_shell_layers", "bottom_shell_layers",
        "sparse_infill_density", "sparse_infill_pattern", "sparse_infill_strategy"};
    return keys;
}
std::string validate_process_changes(const json& changes, const ProcessContext& context)
{
    if (!changes.is_array() || changes.empty() || changes.size() > process_edit_keys().size()) return "invalid_change_count";
    std::set<std::string> seen;
    for (const auto& row : changes) {
        if (!row.is_object() || row.size() != 2 || !row.contains("key") || !row.contains("value") || !row["key"].is_string())
            return "invalid_change_shape";
        const auto key = row["key"].get<std::string>();
        if (std::find(process_edit_keys().begin(), process_edit_keys().end(), key) == process_edit_keys().end()) return "setting_outside_scope";
        if (!seen.insert(key).second) return "duplicate_setting";
        if (!context.definitions.contains(key) || !context.values.contains(key)) return "definition_unavailable";
        const auto& def = context.definitions.at(key);
        const auto& value = row.at("value");
        const std::string type = def.value("type", "");
        if (type == "enum") {
            if (!value.is_string() || !def.contains("enum") || !def["enum"].is_array() ||
                std::find(def["enum"].begin(), def["enum"].end(), value) == def["enum"].end()) return "invalid_enum";
        } else if (type == "integer" || type == "number") {
            if (!value.is_number() || (type == "integer" && !value.is_number_integer())) return "invalid_numeric_type";
            const double number = value.get<double>();
            if (!std::isfinite(number) || !def.contains("minimum") || !def.contains("maximum") ||
                number < def.at("minimum").get<double>() || number > def.at("maximum").get<double>()) return "value_out_of_range";
        } else return "definition_unavailable";
    }
    return {};
}
std::vector<std::pair<std::string, std::string>> serialize_process_changes(const json& changes)
{
    std::vector<std::pair<std::string, std::string>> out;
    for (const auto& row : changes) {
        const std::string key = row.at("key");
        const auto& value = row.at("value");
        out.emplace_back(key, value.is_string() ? value.get<std::string>() : value.dump());
    }
    return out;
}
namespace {
json schema(json properties, json required) { return {{"type","object"},{"properties",std::move(properties)},
    {"required",std::move(required)},{"additionalProperties",false}}; }
json identifier() { return {{"type","string"}}; }
bool pending(const ProcessResult& r) { return r.state == "queued" || r.state == "starting"; }
}
std::optional<uint16_t> ProcessActionCore::requested_port(const char* value)
{
    if (!value) return {};
    const std::string text(value); unsigned port = 0;
    auto r = std::from_chars(text.data(), text.data()+text.size(), port);
    if (text.empty() || r.ec != std::errc() || r.ptr != text.data()+text.size() || !port || port > 65535)
        throw std::invalid_argument("ORCA_MCP_PROCESS_PORT must be an integer from 1 to 65535");
    return uint16_t(port);
}
ProcessActionCore::ProcessActionCore(std::string session) : m_session(std::move(session))
{
    auto add = [this](const char* key, const char* description, json input, bool read) {
        NativeCommand c; c.key=key; c.description=description; c.input_schema=std::move(input);
        c.listed=c.inline_call=c.idempotent=true; c.read_only=read; c.journal=false;
        c.guard=read ? GuardClass::Inspect : GuardClass::Mutate; m_catalog.add(std::move(c));
    };
    add("project_process_context", "Read approved global process values and native bounds. Object/plate overrides may still apply. No preset saving.",
        schema(json::object(),json::array()),true);
    add("project_process_apply", "Queue a bounded project process edit. Fetch context first; reuse request_id after disconnects. Never saves a preset or starts slicing.",
        schema({{"request_id",identifier()},{"context",identifier()}, {"changes",{{"type","array"}}}}, {"request_id","context","changes"}),false);
    add("project_process_status", "Read an owned receipt. Restored means config restored with caches invalidated; indeterminate requires native inspection and endpoint restart.",
        schema({{"job",identifier()}},{"job"}),true);
    m_catalog.seal();
}
json ProcessActionCore::envelope(const Job& j) const
{
    return {{"job",j.request.id},{"state",j.result.state},{"code",j.result.code},{"terminal",!pending(j.result)},
        {"before",j.result.before},{"after",j.result.after},{"cache_invalidated",j.result.cache_invalidated},
        {"preset_saved",false},{"scope","global_project_process"}};
}
void ProcessActionCore::expire(Clock::time_point now)
{
    for (auto& row:m_jobs) if (row.second.result.state=="queued" && now-row.second.queued>=std::chrono::seconds(10))
        row.second.result={"rejected","queue_expired_not_started"};
}
ToolResult ProcessActionCore::call(const NativeCommand& requested,const json& args,const json&)
{
    const auto* command=m_catalog.find(requested.key);
    if (!command) return ToolResult::error("Tool unavailable in project-process endpoint");
    if (auto error=validate_arguments(command->input_schema,args); !error.empty()) return ToolResult::error(error);
    for (const char* key:{"request_id","job","context"}) if (args.contains(key)) {
        const auto& id=args.at(key).get_ref<const std::string&>();
        if (id.empty() || id.size()>(std::string(key)=="context" ? 128u:64u)) return ToolResult::error("Invalid identifier length");
    }
    std::lock_guard<std::mutex> lock(m_mutex); auto now=Clock::now(); expire(now);
    if (m_stopped) return ToolResult::error("Process endpoint stopped; inspect native state");
    if (command->key=="project_process_status") {
        auto it=m_jobs.find(args.at("job").get<std::string>());
        return it==m_jobs.end() ? ToolResult::error("No job owned by this endpoint") : ToolResult::ok(envelope(it->second));
    }
    if (command->key=="project_process_apply") {
        auto it=m_jobs.find(args.at("request_id").get<std::string>());
        if (it!=m_jobs.end()) return args==it->second.arguments ? ToolResult::ok(envelope(it->second)) : ToolResult::error("request_id names a different request");
    }
    if (!m_valid || now<m_captured || now-m_captured>std::chrono::seconds(5)) return ToolResult::error("GUI context unavailable or stale");
    const auto context=m_session+":"+std::to_string(m_context.revision);
    if (command->key=="project_process_context") return ToolResult::ok({{"context",context},{"identity",m_context.identity},
        {"values",m_context.values},{"definitions",m_context.definitions},{"refusal",m_context.refusal},{"ready",m_context.refusal.empty() && !m_indeterminate},
        {"inspection_required",m_indeterminate},{"scope","global_project_process"},{"overrides_may_apply",true},{"preset_saved",false}});
    if (args.at("context")!=context) return ToolResult::error("Context changed; no edit queued");
    if (!m_context.refusal.empty()) return ToolResult::error("Native process edit unavailable",{{"code",m_context.refusal}});
    if (m_indeterminate) return ToolResult::error("Inspect native state and restart endpoint before further edits");
    for (const auto& row:m_jobs) if (pending(row.second.result)) return ToolResult::error("An edit is already pending");
    if (m_jobs.size()>=max_jobs) return ToolResult::error("Session history limit reached");
    if (auto error=validate_process_changes(args.at("changes"),m_context); !error.empty()) return ToolResult::error("Invalid process change",{{"code",error}});
    const std::string id=args.at("request_id");
    Job j{{id,m_context.revision,args.at("changes")},args,{"queued",{}},now};
    return ToolResult::ok(envelope(m_jobs.emplace(id,std::move(j)).first->second));
}
void ProcessActionCore::publish(ProcessContext c,Clock::time_point now)
{
    std::lock_guard<std::mutex> lock(m_mutex); if(!m_stopped){m_context=std::move(c);m_captured=now;m_valid=true;expire(now);}
}
void ProcessActionCore::invalidate(Clock::time_point now) {std::lock_guard<std::mutex> lock(m_mutex);m_valid=false;expire(now);}
void ProcessActionCore::stop()
{
    std::lock_guard<std::mutex> lock(m_mutex);m_stopped=true;m_valid=false;
    for(auto& row:m_jobs) if(pending(row.second.result)) row.second.result={row.second.result.state=="queued"?"rejected":"indeterminate","endpoint_stopped"};
}
std::optional<ProcessActionCore::Start> ProcessActionCore::take_start(Clock::time_point now)
{
    std::lock_guard<std::mutex> lock(m_mutex);expire(now);
    if(m_stopped || !m_valid || m_indeterminate || now<m_captured || now-m_captured>std::chrono::seconds(5)) return {};
    for(auto& row:m_jobs) if(row.second.result.state=="starting") return {};
    for(auto& row:m_jobs) if(row.second.result.state=="queued") {
        auto& j=row.second;
        if(j.request.revision!=m_context.revision || !m_context.refusal.empty() || !validate_process_changes(j.request.changes,m_context).empty()){
            j.result={"superseded","context_changed_before_start"};continue;
        }
        j.result.state="starting";return j.request;
    }
    return {};
}
void ProcessActionCore::update(const std::string& id,ProcessResult r)
{
    std::lock_guard<std::mutex> lock(m_mutex);auto it=m_jobs.find(id);
    if(m_stopped || it==m_jobs.end() || it->second.result.state!="starting") return;
    static const std::set<std::string> terminal {"applied","unchanged","rejected","restored","superseded","indeterminate"};
    if(!terminal.count(r.state)) r={"indeterminate","invalid_native_result"};
    if(r.state=="indeterminate") m_indeterminate=true;
    it->second.result=std::move(r);
    m_valid=false; // No next mutation until a new GUI snapshot has been captured.
}
}}}
