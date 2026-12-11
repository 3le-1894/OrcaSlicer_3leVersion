#pragma once
#include "McpProtocol.hpp"
#include <chrono>
#include <map>
#include <mutex>
#include <optional>

namespace Slic3r { namespace GUI { namespace Mcp {
// Pure bounded policy/queue. Native configuration and GUI objects never cross this boundary.
struct ProcessContext {
    uint64_t revision = 0;
    std::string refusal;
    nlohmann::json values = nlohmann::json::object();
    nlohmann::json definitions = nlohmann::json::object();
    nlohmann::json identity = nlohmann::json::object();
};
struct ProcessResult {
    std::string state = "rejected", code;
    nlohmann::json before = nlohmann::json::object(), after = nlohmann::json::object();
    bool cache_invalidated = false;
};
const std::vector<std::string>& process_edit_keys();
// Returns a fixed diagnostic code, never echoes arbitrary values or config text.
std::string validate_process_changes(const nlohmann::json& changes, const ProcessContext& context);
std::vector<std::pair<std::string, std::string>> serialize_process_changes(const nlohmann::json& changes);

class ProcessActionCore final : public ToolCaller {
public:
    using Clock = std::chrono::steady_clock;
    static constexpr size_t max_jobs = 64;
    explicit ProcessActionCore(std::string session);
    static std::optional<uint16_t> requested_port(const char* value);
    const CommandCatalog& catalog() const { return m_catalog; }
    ToolResult call(const NativeCommand&, const nlohmann::json&, const nlohmann::json& = {}) override;
    void publish(ProcessContext, Clock::time_point now = Clock::now());
    void invalidate(Clock::time_point now = Clock::now());
    void stop();
    struct Start { std::string id; uint64_t revision; nlohmann::json changes; };
    std::optional<Start> take_start(Clock::time_point now = Clock::now());
    void update(const std::string&, ProcessResult);
private:
    struct Job { Start request; nlohmann::json arguments; ProcessResult result; Clock::time_point queued; };
    nlohmann::json envelope(const Job&) const;
    void expire(Clock::time_point);
    CommandCatalog m_catalog;
    const std::string m_session;
    std::mutex m_mutex;
    ProcessContext m_context;
    Clock::time_point m_captured;
    std::map<std::string, Job> m_jobs;
    bool m_valid = false, m_stopped = false, m_indeterminate = false;
};
}}}
