#pragma once

#include "McpProtocol.hpp"
#include "SliceOwner.hpp"
#include <chrono>
#include <functional>
#include <map>
#include <mutex>
#include <optional>

namespace Slic3r { namespace GUI { namespace Mcp {

// HTTP threads only access bounded values/queues. The endpoint's GUI timer drains commands;
// no worker waits for the GUI, and shutdown cannot deadlock joining an HTTP handler.
class SliceActionCore final : public ToolCaller
{
public:
    using Clock = std::chrono::steady_clock;
    static constexpr size_t max_jobs = 64;
    explicit SliceActionCore(std::string session);
    static std::optional<uint16_t> requested_port(const char* value);
    const CommandCatalog& catalog() const { return m_catalog; }
    ToolResult call(const NativeCommand&, const nlohmann::json& args,
                    const nlohmann::json& origin = {}) override;
    void publish(SliceContext context, Clock::time_point now = Clock::now());
    void invalidate(Clock::time_point now = Clock::now());
    void stop();
    struct Start { std::string id; uint64_t revision; int plate; };
    std::optional<Start> take_start(Clock::time_point now = Clock::now());
    std::optional<std::string> take_cancel();
    void update(const std::string& id, SliceResult result);

private:
    struct Job {
        Start request;
        SliceResult result{SliceState::Queued, {}, 0};
        Clock::time_point queued;
        bool cancel = false;
    };
    nlohmann::json envelope(const Job&) const;
    void expire(Clock::time_point now);
    CommandCatalog m_catalog;
    const std::string m_session;
    std::mutex m_mutex;
    SliceContext m_context;
    Clock::time_point m_captured;
    std::map<std::string, Job> m_jobs;
    std::string m_active;
    bool m_valid = false, m_stopped = false;
};

}}}
