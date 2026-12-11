#include "ProcessActionEndpoint.hpp"
#include "ProcessActionCore.hpp"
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

ProcessActionEndpoint::ProcessActionEndpoint() : m_timer(this), m_core(std::make_shared<ProcessActionCore>(random_token()))
{
    Bind(wxEVT_TIMER, [this](wxTimerEvent&) { refresh(); }, m_timer.GetId());
}
ProcessActionEndpoint::~ProcessActionEndpoint() { stop(); }

void ProcessActionEndpoint::refresh()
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
        m_core->publish(app.plater()->mcp_process_context());
        if (auto request = m_core->take_start()) {
            try {
                m_core->update(request->id, app.plater()->mcp_apply_process(request->revision, request->changes));
            } catch (...) {
                m_core->update(request->id, {"indeterminate", "native_exception_inspect_before_retry"});
            }
        }
    } catch (...) {
        m_core->invalidate();
    }
}

bool ProcessActionEndpoint::start(unsigned short port, std::string& error)
{
    wxASSERT(wxIsMainThread());
    m_datadir = data_dir();
    const auto scope = CredentialScope::ProcessActions;
    const auto token = load_or_create_token(m_datadir, error, scope);
    if (token.empty()) return false;
    auto core = m_core;
    ServerInfo info;
    info.name = "orcaslicer-project-process"; info.title = "OrcaSlicer project process edits"; info.version = "0.1.0";
    info.instructions = "Opt-in bounded global project-process edits. Object/plate overrides may still apply. "
                        "Fetch project_process_context first and reuse request_id after disconnects. Poll owned receipts. "
                        "Automatic/background slicing must be disabled manually. No preset saving, slicing, export, scripts or printer commands. "
                        "Restored may invalidate slice caches; indeterminate requires native inspection and endpoint restart.";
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
                                    {"scope", "project_process_edit"}}, error, scope)) {
        m_http->stop(); return false;
    }
    m_owns_discovery = true;
    refresh();
    m_timer.Start(150);
    return true;
}

void ProcessActionEndpoint::stop()
{
    wxASSERT(wxIsMainThread());
    m_timer.Stop();
    m_core->stop();
    if (m_http) m_http->stop();
    if (m_owns_discovery) {
        remove_discovery(m_datadir, CredentialScope::ProcessActions);
        m_owns_discovery = false;
    }
}

}}}
