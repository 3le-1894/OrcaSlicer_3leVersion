#include "SliceOwner.hpp"
#include <utility>

namespace Slic3r { namespace GUI { namespace Mcp {

const char* slice_state_name(SliceState s)
{
    switch (s) {
    case SliceState::Queued: return "queued";
    case SliceState::Starting: return "starting";
    case SliceState::Running: return "running";
    case SliceState::Cancelling: return "cancelling";
    case SliceState::AwaitingCompletion: return "awaiting_completion";
    case SliceState::AlreadySliced: return "already_sliced";
    case SliceState::Succeeded: return "succeeded";
    case SliceState::Failed: return "failed";
    case SliceState::Cancelled: return "cancelled";
    case SliceState::Superseded: return "superseded";
    case SliceState::Indeterminate: return "indeterminate";
    }
    return "indeterminate";
}

bool slice_terminal(SliceState s)
{
    return s != SliceState::Queued && s != SliceState::Starting && s != SliceState::Running &&
           s != SliceState::Cancelling && s != SliceState::AwaitingCompletion;
}

void SliceOwner::changed()
{
    ++m_revision;
    finish(SliceState::Superseded, "context_changed");
}

void SliceOwner::begin() { m_run_revision = m_revision; m_result = {SliceState::Starting, {}, 0}; m_completion_wait.reset(); }
void SliceOwner::started(uint64_t run)
{
    if (m_result.state == SliceState::Starting && run != 0)
        m_result = {SliceState::Running, {}, run};
}
void SliceOwner::finish(SliceState state, std::string code)
{
    if (!slice_terminal(m_result.state)) {
        m_result.state = state;
        m_result.code = std::move(code);
    }
}
bool SliceOwner::owns(uint64_t run) const
{
    return (m_result.state == SliceState::Running || m_result.state == SliceState::Cancelling ||
            m_result.state == SliceState::AwaitingCompletion) && run != 0 && run == m_result.run;
}
void SliceOwner::request_cancel()
{
    if (m_result.state == SliceState::Running)
        m_result.state = SliceState::Cancelling;
}
void SliceOwner::observe(uint64_t run, bool worker_running, Clock::time_point now)
{
    if (m_result.run == 0 || slice_terminal(m_result.state)) return;
    if (run != m_result.run) {
        finish(SliceState::Superseded, "different_native_run");
    } else if (!worker_running) {
        // stop() can consume a FINISHED worker whose stamped completion is still queued.
        // An idle worker is neither failure nor proof of cancellation. Give the callback a
        // bounded window; losing it leaves an uncertain outcome, never a retryable failure.
        if (!m_completion_wait) m_completion_wait = now;
        m_result.state = SliceState::AwaitingCompletion;
        if (now - *m_completion_wait >= completion_grace)
            finish(SliceState::Indeterminate, "native_completion_unavailable_inspect_before_retry");
    }
}
void SliceOwner::complete(uint64_t run, bool success, bool cancelled)
{
    if (owns(run))
        finish(cancelled ? SliceState::Cancelled : success ? SliceState::Succeeded : SliceState::Failed,
               cancelled ? "native_cancelled" : success ? "" : "native_slice_error");
}

}}}
