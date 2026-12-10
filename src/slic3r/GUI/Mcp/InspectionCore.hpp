#pragma once

#include "McpProtocol.hpp"

#include <chrono>
#include <mutex>
#include <optional>

namespace Slic3r { namespace GUI { namespace Mcp {

// A deliberately separate, sealed catalog: no NativeCommands, plugin sources, generic tool_call,
// scripts, jobs or GUI callbacks. Requests read copies published by the UI thread. This avoids
// importing mutating owners (and their dependencies) for the first inspection-only integration.
class InspectionCore final : public ToolCaller
{
public:
    using Clock = std::chrono::steady_clock;
    static constexpr int max_snapshot_age_ms = 5000;
    static constexpr int max_items = 1000;

    InspectionCore();
    void publish(nlohmann::json snapshot, Clock::time_point captured = Clock::now());
    void invalidate();
    void stop();
    ToolResult call(const NativeCommand&, const nlohmann::json& args,
                    const nlohmann::json& origin = nlohmann::json()) override;
    const CommandCatalog& catalog() const { return m_catalog; }
    static const std::vector<std::string>& setting_keys(const std::string& target);
    // Missing means disabled. Empty, malformed or out-of-range values refuse activation.
    static std::optional<uint16_t> requested_port(const char* value);

private:
    CommandCatalog m_catalog;
    std::mutex m_mutex;
    nlohmann::json m_snapshot;
    Clock::time_point m_captured;
    uint64_t m_sequence = 0;
    bool m_stopped = false;
};

}}} // namespace Slic3r::GUI::Mcp
