#pragma once
#include "McpProtocol.hpp"
#include <chrono>
#include <cstdint>
#include <map>
#include <mutex>
#include <optional>
#include <vector>

namespace Slic3r { namespace GUI { namespace Mcp {

struct PlateContext {
    uint64_t revision = 0;
    int selected = 0; // Public plate numbers are one-based, as in inspection/slice/export.
    std::vector<uint64_t> ids; // Ordered native plate identities; never retain native pointers.
    std::string refusal;
};
struct PlateResult {
    std::string state = "queued", code;
    int selected = 0;
    bool changed = false;
};

// Bounded value-only queue. The GUI timer must recheck native context before mutation.
class PlateActionCore final : public ToolCaller {
public:
    using Clock = std::chrono::steady_clock;
    static constexpr size_t max_jobs = 64;
    explicit PlateActionCore(std::string session);
    static std::optional<uint16_t> requested_port(const char* value);
    const CommandCatalog& catalog() const { return m_catalog; }
    ToolResult call(const NativeCommand&, const nlohmann::json&, const nlohmann::json& = {}) override;
    void publish(PlateContext, Clock::time_point now = Clock::now());
    void invalidate();
    void stop();
    struct Start { std::string id; PlateContext context; int plate; };
    std::optional<Start> take_start(Clock::time_point now = Clock::now());
    void update(const std::string& id, PlateResult);
private:
    struct Job { Start request; nlohmann::json arguments; PlateResult result; Clock::time_point queued; };
    std::string token(const PlateContext&) const;
    nlohmann::json envelope(const Job&) const;
    void expire(Clock::time_point);
    void reject_queued(const char* code);
    CommandCatalog m_catalog;
    const std::string m_session;
    std::mutex m_mutex;
    PlateContext m_context;
    Clock::time_point m_captured;
    std::map<std::string, Job> m_jobs;
    bool m_valid = false, m_stopped = false;
};
}}}
