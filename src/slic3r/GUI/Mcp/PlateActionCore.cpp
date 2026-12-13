#include "PlateActionCore.hpp"
#include "McpArguments.hpp"
#include <charconv>
#include <stdexcept>
#include <set>
#include <algorithm>

namespace Slic3r { namespace GUI { namespace Mcp {
using nlohmann::json;
namespace {
bool terminal(const PlateResult& r) { return r.state != "queued" && r.state != "running"; }
bool same(const PlateContext& a, const PlateContext& b) {
    return a.revision == b.revision && a.selected == b.selected && a.ids == b.ids;
}
bool valid(const PlateContext& c) {
    return c.revision && !c.ids.empty() && c.ids.size() <= 36 && c.selected > 0 &&
           size_t(c.selected) <= c.ids.size() && !std::count(c.ids.begin(), c.ids.end(), uint64_t(0)) &&
           std::set<uint64_t>(c.ids.begin(), c.ids.end()).size() == c.ids.size();
}
json schema(json props, json required) {
    return {{"type","object"},{"properties",props},{"required",required},{"additionalProperties",false}};
}
}
std::optional<uint16_t> PlateActionCore::requested_port(const char* value) {
    if (!value) return {};
    const std::string text(value); unsigned port = 0;
    const auto r = std::from_chars(text.data(), text.data() + text.size(), port);
    if (text.empty() || r.ec != std::errc() || r.ptr != text.data() + text.size() || !port || port > 65535)
        throw std::invalid_argument("ORCA_MCP_PLATE_PORT must be an integer from 1 to 65535");
    return uint16_t(port);
}
PlateActionCore::PlateActionCore(std::string session) : m_session(std::move(session)) {
    auto add = [this](const char* key, const char* description, json input, bool read) {
        NativeCommand c; c.key = key; c.description = description; c.input_schema = std::move(input);
        c.listed = c.inline_call = c.idempotent = true; c.journal = false; c.read_only = read;
        c.guard = read ? GuardClass::Inspect : GuardClass::Mutate; m_catalog.add(std::move(c));
    };
    const json str = {{"type","string"}};
    add("plate_selection_context", "Read current plate selection and context. Selection requires Prepare view and automatic/background slicing off.",
        schema(json::object(), json::array()), true);
    add("plate_select", "Queue selection of one existing plate (one-based). Reuse the exact request_id after disconnects; selection never starts a slice.",
        schema({{"request_id",str},{"context",str},{"plate",{{"type","integer"},{"minimum",1},{"maximum",36}}}},
               {"request_id","context","plate"}), false);
    add("plate_selection_status", "Read this session's immutable selection receipt. Retrying a completed request does not navigate again.",
        schema({{"job",str}}, {"job"}), true);
    m_catalog.seal();
}
std::string PlateActionCore::token(const PlateContext& c) const { return m_session + ":" + std::to_string(c.revision); }
json PlateActionCore::envelope(const Job& j) const {
    return {{"job",j.request.id},{"state",j.result.state},{"code",j.result.code},{"terminal",terminal(j.result)},
            {"plate",j.request.plate},{"selected",j.result.selected},{"changed",j.result.changed}};
}
void PlateActionCore::expire(Clock::time_point now) {
    for (auto& row : m_jobs) if (row.second.result.state == "queued" && now - row.second.queued >= std::chrono::seconds(10))
        row.second.result = {"rejected","queue_expired_not_started"};
}
void PlateActionCore::reject_queued(const char* code) {
    for (auto& row : m_jobs) if (row.second.result.state == "queued") row.second.result = {"rejected",code};
}
ToolResult PlateActionCore::call(const NativeCommand& requested, const json& args, const json&) {
    const auto* c = m_catalog.find(requested.key);
    if (!c) return ToolResult::error("Tool unavailable in plate-selection endpoint");
    if (auto error = validate_arguments(c->input_schema,args); !error.empty()) return ToolResult::error(error);
    // Do not accept float/string aliases for plate numbers, even integral floats.
    if (args.contains("plate") && !args.at("plate").is_number_integer()) return ToolResult::error("plate must be an integer");
    for (const char* key : {"request_id","job","context"}) if (args.contains(key)) {
        const auto& s = args.at(key).get_ref<const std::string&>();
        if (s.empty() || s.size() > (std::string(key) == "context" ? 256u : 100u) || s.find('\0') != std::string::npos)
            return ToolResult::error("Plate selection argument exceeds limits");
    }
    std::lock_guard<std::mutex> lock(m_mutex); const auto now = Clock::now(); expire(now);
    if (c->key == "plate_selection_status") {
        const auto it = m_jobs.find(args.at("job").get<std::string>());
        return it == m_jobs.end() ? ToolResult::error("No selection owned by this session") : ToolResult::ok(envelope(it->second));
    }
    if (c->key == "plate_select") {
        const auto it = m_jobs.find(args.at("request_id").get<std::string>());
        if (it != m_jobs.end()) {
            if (it->second.arguments != args) return ToolResult::error("request_id already names a different selection");
            return ToolResult::ok(envelope(it->second)); // Before freshness/admission; never re-execute old history.
        }
    }
    if (m_stopped) return ToolResult::error("Plate selection endpoint stopped");
    if (!m_valid || now < m_captured || now - m_captured > std::chrono::seconds(5))
        return ToolResult::error("Plate selection context unavailable or stale");
    if (c->key == "plate_selection_context") {
        json plates = json::array();
        for (size_t i = 0; i < m_context.ids.size(); ++i)
            plates.push_back({{"plate",i+1},{"stable_id",std::to_string(m_context.ids[i])}});
        return ToolResult::ok({{"context",token(m_context)},{"selected",m_context.selected},{"plates",plates},
                               {"ready",m_context.refusal.empty()},{"refusal",m_context.refusal},{"prepare_only",true}});
    }
    if (args.at("context") != token(m_context)) return ToolResult::error("Plate selection context changed; nothing queued");
    if (!m_context.refusal.empty()) return ToolResult::error("Selection unavailable", {{"code",m_context.refusal}});
    const int plate = args.at("plate").get<int>();
    if (plate < 1 || size_t(plate) > m_context.ids.size()) return ToolResult::error("No such plate");
    for (const auto& row : m_jobs) {
        if (!terminal(row.second.result)) return ToolResult::error("A selection is already pending");
        if (row.second.result.state == "indeterminate") return ToolResult::error("Inspect native state before more plate selections");
    }
    if (m_jobs.size() >= max_jobs) return ToolResult::error("Selection session limit reached; receipts retained for duplicate protection");
    const std::string id = args.at("request_id"); Job j{{id,m_context,plate},args,{},now};
    return ToolResult::ok(envelope(m_jobs.emplace(id,std::move(j)).first->second));
}
void PlateActionCore::publish(PlateContext c, Clock::time_point now) {
    std::lock_guard<std::mutex> lock(m_mutex);
    if (m_stopped) return;
    if (!valid(c) && c.refusal.empty()) c.refusal = "invalid_native_plate_context";
    if (!same(c,m_context) || !c.refusal.empty()) reject_queued("context_changed_before_start");
    m_context = std::move(c); m_captured = now; m_valid = true; expire(now);
}
void PlateActionCore::invalidate() {
    std::lock_guard<std::mutex> lock(m_mutex); m_valid = false; reject_queued("context_unavailable_before_start");
}
void PlateActionCore::stop() {
    std::lock_guard<std::mutex> lock(m_mutex); m_stopped = true; m_valid = false;
    for (auto& row : m_jobs) if (!terminal(row.second.result))
        row.second.result = {row.second.result.state == "queued" ? "rejected" : "indeterminate","endpoint_stopped"};
}
std::optional<PlateActionCore::Start> PlateActionCore::take_start(Clock::time_point now) {
    std::lock_guard<std::mutex> lock(m_mutex); expire(now);
    if (m_stopped || !m_valid || now < m_captured || now - m_captured > std::chrono::seconds(5)) return {};
    for (auto& row : m_jobs) if (row.second.result.state == "queued") {
        auto& j = row.second;
        if (!same(j.request.context,m_context) || !m_context.refusal.empty()) {j.result = {"rejected","context_changed_before_start"}; continue;}
        j.result.state = "running"; return j.request;
    }
    return {};
}
void PlateActionCore::update(const std::string& id, PlateResult result) {
    std::lock_guard<std::mutex> lock(m_mutex); const auto it = m_jobs.find(id);
    if (!m_stopped && it != m_jobs.end() && !terminal(it->second.result)) it->second.result = std::move(result);
}
}}}
