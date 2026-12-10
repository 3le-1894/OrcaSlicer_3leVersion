#include "SliceActionEndpoint.hpp"
#include "SliceActionCore.hpp"
#include "McpHttpServer.hpp"
#include "McpToken.hpp"
#include "slic3r/GUI/GUI_App.hpp"
#include "slic3r/GUI/Plater.hpp"
#include "libslic3r/Utils.hpp"
#include "ModalGuard.hpp"
#include <wx/thread.h>
#ifdef _WIN32
#include <windows.h>
#else
#include <unistd.h>
#endif

namespace Slic3r { namespace GUI { namespace Mcp {

SliceActionEndpoint::SliceActionEndpoint() : m_timer(this), m_core(std::make_shared<SliceActionCore>(random_token()))
{
    Bind(wxEVT_TIMER, [this](wxTimerEvent&) { refresh(); }, m_timer.GetId());
}
SliceActionEndpoint::~SliceActionEndpoint() { stop(); }

void SliceActionEndpoint::refresh()
{
    wxASSERT(wxIsMainThread());
    auto& app = wxGetApp();
    if (m_refreshing) return; // A native nested event loop cannot dispatch a second start/cancel.
    if (app.is_closing() || app.is_recreating_gui() || !app.plater() || !app.preset_bundle) {
        m_core->invalidate(); return;
    }
    if (native_modal_open()) {
        m_core->invalidate();
        return;
    }
    struct Refreshing {
        bool& value;
        explicit Refreshing(bool& v) : value(v) { value = true; }
        ~Refreshing() { value = false; }
    } refreshing(m_refreshing);
    // No raw GUI pointer crosses a timer tick or is captured by an HTTP closure.
    try {
        if (!m_active.empty()) {
            m_core->update(m_active, app.plater()->mcp_slice_result());
            if (m_core->take_cancel()) m_core->update(m_active, app.plater()->mcp_cancel_slice());
        }
        m_core->publish(app.plater()->mcp_slice_context());
        if (auto request = m_core->take_start()) {
            m_active = request->id;
            m_core->update(m_active, app.plater()->mcp_start_slice(request->revision, request->plate));
        }
    } catch (...) {
        m_core->invalidate();
        if (!m_active.empty()) m_core->update(m_active, {SliceState::Indeterminate, "native_exception_inspect_before_retry", 0});
    }
}

bool SliceActionEndpoint::start(unsigned short port, std::string& error)
{
    wxASSERT(wxIsMainThread());
    m_datadir = data_dir();
    const auto scope = CredentialScope::SliceActions;
    const auto token = load_or_create_token(m_datadir, error, scope);
    if (token.empty()) return false;
    auto core = m_core;
    ServerInfo info;
    info.name = "orcaslicer-slice-actions"; info.title = "OrcaSlicer selected-plate slicing"; info.version = "0.1.0";
    info.instructions = "Opt-in FFF selected-plate slicing only. Fetch slice_context; reuse request_id after disconnects. "
                        "Poll owned jobs; indeterminate requires native inspection before retry. No export, scripts, settings edits or printer commands.";
    auto protocol = std::make_shared<McpProtocol>(core->catalog(), *core, std::move(info));
    HttpLimits limits; limits.max_body = 16u << 10; limits.max_connections = 8;
    m_http = std::make_unique<McpHttpServer>(token, [core, protocol](const PostRequest& request) { return protocol->handle_post(request); }, limits);
    if (!m_http->start(port, error)) return false;
#ifdef _WIN32
    const auto pid = GetCurrentProcessId();
#else
    const auto pid = getpid();
#endif
    if (!write_discovery(m_datadir, {{"url", "http://127.0.0.1:" + std::to_string(m_http->port()) + "/mcp"},
                                    {"port", m_http->port()}, {"pid", pid}, {"version", "0.1.0"}, {"token", token},
                                    {"scope", "selected_plate_slice"}}, error, scope)) {
        m_http->stop(); return false;
    }
    m_owns_discovery = true;
    refresh();
    m_timer.Start(150);
    return true;
}

void SliceActionEndpoint::stop()
{
    wxASSERT(wxIsMainThread());
    m_timer.Stop();
    m_core->stop();
    // Losing the endpoint relinquishes its ownership; it never stops a user's native task.
    if (!m_active.empty() && wxGetApp().plater()) wxGetApp().plater()->mcp_release_slice();
    if (m_http) m_http->stop();
    if (m_owns_discovery) {
        remove_discovery(m_datadir, CredentialScope::SliceActions);
        m_owns_discovery = false;
    }
}

}}}
