#include "SliceActionCore.hpp"
#include "McpArguments.hpp"
#include <charconv>
#include <stdexcept>

namespace Slic3r { namespace GUI { namespace Mcp {
using nlohmann::json;

namespace {
json schema(json properties, json required)
{
    return {{"type", "object"}, {"properties", std::move(properties)}, {"required", std::move(required)}, {"additionalProperties", false}};
}
json identifier() { return {{"type", "string"}, {"minLength", 1}, {"maxLength", 64}}; }
}

std::optional<uint16_t> SliceActionCore::requested_port(const char* value)
{
    if (!value) return {};
    const std::string text(value);
    unsigned port = 0;
    const auto result = std::from_chars(text.data(), text.data() + text.size(), port);
    if (text.empty() || result.ec != std::errc() || result.ptr != text.data() + text.size() || port == 0 || port > 65535)
        throw std::invalid_argument("ORCA_MCP_SLICE_PORT must be an integer from 1 to 65535");
    return uint16_t(port);
}

SliceActionCore::SliceActionCore(std::string session) : m_session(std::move(session))
{
    auto add = [this](const char* key, const char* description, json input, bool read) {
        NativeCommand c;
        c.key = key; c.description = description; c.input_schema = std::move(input);
        c.listed = c.inline_call = c.idempotent = true;
        c.read_only = read; c.journal = false; c.guard = read ? GuardClass::Inspect : GuardClass::Mutate;
        m_catalog.add(std::move(c));
    };
    add("slice_context", "Read the selected plate and context required to queue one FFF slice. No selection changes.", schema(json::object(), json::array()), true);
    add("plate_slice", "Queue one selected-plate slice. Reuse request_id after a timeout; never retry with a new ID until status is known.",
        schema({{"request_id", identifier()}, {"context", {{"type", "string"}, {"minLength", 1}, {"maxLength", 128}}},
                {"plate", {{"type", "integer"}, {"minimum", 1}, {"maximum", 1000}}}}, {"request_id", "context", "plate"}), false);
    add("slice_job_status", "Read a job owned by this action endpoint. Terminal outcomes are immutable.", schema({{"job", identifier()}}, {"job"}), true);
    add("slice_job_cancel", "Request cancellation of this endpoint's queued or active slice only. Cancellation may wait for the GUI.",
        schema({{"job", identifier()}}, {"job"}), false);
    m_catalog.seal();
}

json SliceActionCore::envelope(const Job& j) const
{
    return {{"job", j.request.id}, {"plate", j.request.plate}, {"state", slice_state_name(j.result.state)},
            {"code", j.result.code}, {"terminal", slice_terminal(j.result.state)}, {"cancel_requested", j.cancel}};
}

void SliceActionCore::expire(Clock::time_point now)
{
    for (auto& row : m_jobs)
        if (row.second.result.state == SliceState::Queued && now - row.second.queued >= std::chrono::seconds(10))
            row.second.result = {SliceState::Failed, "queue_expired_not_started", 0};
}

ToolResult SliceActionCore::call(const NativeCommand& requested, const json& args, const json&)
{
    const auto* command = m_catalog.find(requested.key);
    if (!command) return ToolResult::error("Tool is unavailable in the slice-only endpoint");
    if (auto error = validate_arguments(command->input_schema, args); !error.empty()) return ToolResult::error(error);
    // The shared validator does not implement JSON Schema string-length constraints.
    for (const char* key : {"request_id", "job", "context"})
        if (args.contains(key)) {
            const auto& value = args.at(key).get_ref<const std::string&>();
            if (value.empty() || value.size() > (std::string(key) == "context" ? 128u : 64u))
                return ToolResult::error("Identifier is empty or exceeds the slice endpoint limit");
        }
    std::lock_guard<std::mutex> lock(m_mutex);
    const auto now = Clock::now();
    expire(now);
    if (m_stopped) return ToolResult::error("Slice endpoint stopped; inspect native state before another request");
    if (command->key == "slice_job_status" || command->key == "slice_job_cancel") {
        auto it = m_jobs.find(args.at("job").get<std::string>());
        if (it == m_jobs.end()) return ToolResult::error("No job owned by this endpoint");
        auto& job = it->second;
        if (command->key == "slice_job_cancel" && !slice_terminal(job.result.state)) {
            job.cancel = true;
            if (job.result.state == SliceState::Queued) job.result = {SliceState::Cancelled, "cancelled_before_start", 0};
        }
        json out = envelope(job);
        out["gui_snapshot_age_ms"] = m_valid ? json(std::chrono::duration_cast<std::chrono::milliseconds>(now - m_captured).count()) : json();
        return ToolResult::ok(out);
    }
    // Idempotency lookup precedes freshness/busy checks: a disconnected caller always recovers
    // its existing job, but cannot reuse that ID with different target/context arguments.
    if (command->key == "plate_slice") {
        auto it = m_jobs.find(args.at("request_id").get<std::string>());
        if (it != m_jobs.end()) {
            if (args.at("context") != m_session + ":" + std::to_string(it->second.request.revision) || args.at("plate") != it->second.request.plate)
                return ToolResult::error("request_id already names a different request");
            return ToolResult::ok(envelope(it->second));
        }
    }
    if (!m_valid || now < m_captured || now - m_captured > std::chrono::seconds(5))
        return ToolResult::error("GUI context unavailable or stale; no slice queued");
    const std::string context = m_session + ":" + std::to_string(m_context.revision);
    if (command->key == "slice_context")
        return ToolResult::ok({{"context", context}, {"plate", m_context.plate}, {"refusal", m_context.refusal},
                               {"ready", m_context.refusal.empty()}, {"selected_plate_only", true}});
    if (args.at("context") != context || args.at("plate") != m_context.plate)
        return ToolResult::error("Context or selected plate changed; no slice queued");
    if (!m_context.refusal.empty()) return ToolResult::error("Native slice unavailable", {{"code", m_context.refusal}});
    for (const auto& row : m_jobs)
        if (!slice_terminal(row.second.result.state)) return ToolResult::error("An owned slice is already pending");
        else if (row.second.result.state == SliceState::Indeterminate)
            return ToolResult::error("Inspect native state and restart the action endpoint before more slices");
    if (m_jobs.size() >= max_jobs) return ToolResult::error("Session job limit reached; history retained to prevent duplicate execution");
    const std::string id = args.at("request_id");
    Job job{{id, m_context.revision, m_context.plate}, {SliceState::Queued, {}, 0}, now, false};
    return ToolResult::ok(envelope(m_jobs.emplace(id, std::move(job)).first->second));
}

void SliceActionCore::publish(SliceContext context, Clock::time_point now)
{
    std::lock_guard<std::mutex> lock(m_mutex);
    if (!m_stopped) { m_context = std::move(context); m_captured = now; m_valid = true; expire(now); }
}
void SliceActionCore::invalidate(Clock::time_point now)
{
    std::lock_guard<std::mutex> lock(m_mutex);
    m_valid = false; expire(now);
}
void SliceActionCore::stop()
{
    std::lock_guard<std::mutex> lock(m_mutex);
    m_stopped = true; m_valid = false;
    for (auto& row : m_jobs)
        if (!slice_terminal(row.second.result.state))
            row.second.result = {row.second.result.state == SliceState::Queued ? SliceState::Cancelled : SliceState::Indeterminate,
                                 "endpoint_stopped", row.second.result.run};
}
std::optional<SliceActionCore::Start> SliceActionCore::take_start(Clock::time_point now)
{
    std::lock_guard<std::mutex> lock(m_mutex);
    expire(now);
    if (m_stopped || !m_valid || now < m_captured || now - m_captured > std::chrono::seconds(5)) return {};
    for (auto& row : m_jobs)
        if (row.second.result.state == SliceState::Queued) {
            auto& j = row.second;
            if (j.request.revision != m_context.revision || j.request.plate != m_context.plate || !m_context.refusal.empty()) {
                j.result = {SliceState::Superseded, "context_changed_before_start", 0};
                continue;
            }
            j.result.state = SliceState::Starting; m_active = row.first;
            return j.request;
        }
    return {};
}
std::optional<std::string> SliceActionCore::take_cancel()
{
    std::lock_guard<std::mutex> lock(m_mutex);
    if (m_stopped || m_active.empty()) return {};
    const auto& j = m_jobs.at(m_active);
    return j.cancel && !slice_terminal(j.result.state) ? std::optional<std::string>(m_active) : std::nullopt;
}
void SliceActionCore::update(const std::string& id, SliceResult result)
{
    std::lock_guard<std::mutex> lock(m_mutex);
    auto it = m_jobs.find(id);
    if (!m_stopped && it != m_jobs.end() && !slice_terminal(it->second.result.state)) it->second.result = std::move(result);
}

}}}
