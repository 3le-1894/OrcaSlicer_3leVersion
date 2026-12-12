#include "ExportActionEndpoint.hpp"
#include "ExportActionCore.hpp"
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

ExportActionEndpoint::ExportActionEndpoint() : m_timer(this), m_core(std::make_shared<ExportActionCore>(random_token()))
{
    Bind(wxEVT_TIMER, [this](wxTimerEvent&) { refresh(); }, m_timer.GetId());
}
ExportActionEndpoint::~ExportActionEndpoint() { stop(); }

void ExportActionEndpoint::refresh()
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
        m_core->publish(app.plater()->mcp_export_context());
        if (auto request = m_core->take_start()) {
            try {
                m_core->update(request->id, app.plater()->mcp_export_slice(*request, m_root));
            } catch (...) {
                m_core->update(request->id, {"indeterminate", "native_exception_inspect_before_retry", {}, {}});
            }
        }
    } catch (...) {
        m_core->invalidate();
    }
}

bool ExportActionEndpoint::start(unsigned short port, const std::string& root, std::string& error)
{
    wxASSERT(wxIsMainThread());
    if (!ExportFiles::supported()) { error="export_platform_unqualified"; return false; }
    try { ExportFiles probe(root); } catch (...) { error="export_root_invalid_or_unavailable"; return false; }
    m_root = root;
    m_datadir = data_dir();
    const auto scope = CredentialScope::ExportActions;
    const auto token = load_or_create_token(m_datadir, error, scope);
    if (token.empty()) return false;
    auto core = m_core;
    ServerInfo info;
    info.name = "orcaslicer-slice-export"; info.title = "OrcaSlicer completed-slice export"; info.version = "0.1.0";
    info.instructions = "Opt-in Linux completed MCP-owned selected-plate export only. Fetch slice_export_context, queue a filename, "
                        "reuse exact request_id after disconnects and poll slice_export_status. New files only in the configured private folder. "
                        "No slicing, preset edits, upload, scripts or printer commands. Indeterminate requires native inspection before retry.";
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
                                    {"scope", "completed_slice_export"}}, error, scope)) {
        m_http->stop(); return false;
    }
    m_owns_discovery = true;
    if (wxGetApp().plater()) wxGetApp().plater()->mcp_enable_export(true);
    refresh();
    m_timer.Start(150);
    return true;
}

void ExportActionEndpoint::stop()
{
    wxASSERT(wxIsMainThread());
    m_timer.Stop();
    m_core->stop();
    if (wxGetApp().plater()) wxGetApp().plater()->mcp_enable_export(false);
    if (m_http) m_http->stop();
    if (m_owns_discovery) {
        remove_discovery(m_datadir, CredentialScope::ExportActions);
        m_owns_discovery = false;
    }
}

}}}
