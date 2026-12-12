#pragma once

#include <cstdint>
#include <chrono>
#include <optional>
#include <string>

namespace Slic3r { namespace GUI { namespace Mcp {

enum class SliceState { Queued, Starting, Running, Cancelling, AwaitingCompletion, AlreadySliced, Succeeded, Failed, Cancelled, Superseded, Indeterminate };
const char* slice_state_name(SliceState state);
bool slice_terminal(SliceState state);

struct SliceResult
{
    SliceState state = SliceState::Failed;
    std::string code;
    uint64_t run = 0;
};

struct SliceContext
{
    uint64_t revision = 0;
    int plate = 0; // Public, one-based. The first candidate never changes selection.
    std::string refusal;
};

// UI-thread owner. Only a completion stamped by the background worker with our run ID can
// succeed. A project/UI update conservatively relinquishes ownership, without cancelling work.
// Terminal results are immutable, including when an old completion arrives after another run.
class SliceOwner
{
public:
    using Clock = std::chrono::steady_clock;
    static constexpr std::chrono::seconds completion_grace{2};
    uint64_t revision() const { return m_revision; }
    const SliceResult& result() const { return m_result; }
    bool artifact_current(uint64_t run) const { return run != 0 && run == m_result.run && m_result.state == SliceState::Succeeded && m_run_revision == m_revision; }
    void changed();
    void begin();
    void started(uint64_t run);
    void finish(SliceState state, std::string code = {});
    void complete(uint64_t run, bool success, bool cancelled);
    void request_cancel();
    void observe(uint64_t run, bool worker_running, Clock::time_point now = Clock::now());
    bool owns(uint64_t run) const;

private:
    uint64_t m_revision = 1, m_run_revision = 0;
    SliceResult m_result;
    std::optional<Clock::time_point> m_completion_wait;
};

}}}
