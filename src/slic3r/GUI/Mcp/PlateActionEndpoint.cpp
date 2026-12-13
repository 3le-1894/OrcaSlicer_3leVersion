#include "PlateActionEndpoint.hpp"
#include "PlateActionCore.hpp"
#include "McpHttpServer.hpp"
#include "McpToken.hpp"
#include "ModalGuard.hpp"
#include "slic3r/GUI/GUI_App.hpp"
#include "slic3r/GUI/Plater.hpp"
#include "libslic3r/Utils.hpp"
#include <wx/thread.h>
#ifdef _WIN32
#include <windows.h>
#else
#include <unistd.h>
#endif

namespace Slic3r { namespace GUI { namespace Mcp {
PlateActionEndpoint::PlateActionEndpoint() : m_timer(this), m_core(std::make_shared<PlateActionCore>(random_token())) {
    Bind(wxEVT_TIMER, [this](wxTimerEvent&) { refresh(); }, m_timer.GetId());
}
PlateActionEndpoint::~PlateActionEndpoint() { stop(); }
void PlateActionEndpoint::refresh() {
    wxASSERT(wxIsMainThread());
    auto& app = wxGetApp();
    if (m_refreshing) return;
    if (app.is_closing() || app.is_recreating_gui() || !app.plater() || !app.preset_bundle || native_modal_open()) {
        m_core->invalidate(); return;
    }
    struct Refreshing { bool& flag; Refreshing(bool& f):flag(f){flag=true;} ~Refreshing(){flag=false;} } refreshing(m_refreshing);
    std::string active;
    // No GUI objects, config or callbacks cross the HTTP thread boundary.
    try {
        m_core->publish(app.plater()->mcp_plate_context());
        if (auto request = m_core->take_start()) {
            active = request->id;
            m_core->update(request->id, app.plater()->mcp_select_plate(*request));
        }
    } catch (...) {
        // Native mutation catches its own uncertain outcomes. A context capture failure
        // cannot execute a queued selection or expose exception text/configuration.
        m_core->invalidate();
        if (!active.empty()) m_core->update(active,{"indeterminate","native_exception_inspect_before_retry"});
    }
}
bool PlateActionEndpoint::start(unsigned short port, std::string& error) {
    wxASSERT(wxIsMainThread());
    m_datadir = data_dir();
    const auto scope = CredentialScope::PlateActions;
    const auto token = load_or_create_token(m_datadir,error,scope);
    if (token.empty()) return false;
    auto core = m_core;
    ServerInfo info;
    info.name = "orcaslicer-plate-actions"; info.title = "OrcaSlicer existing-plate selection"; info.version = "0.1.0";
    info.instructions = "Opt-in existing FFF plate selection in Prepare only; automatic/background slicing must be off. "
        "Fetch plate_selection_context, select a one-based plate and poll plate_selection_status. Reuse exact request_id after disconnects. "
        "Selection never slices or adopts cached slice ownership. Indeterminate requires native inspection/reopen before retry. "
        "No creation, deletion, arrangement, settings, export or printer commands.";
    auto protocol = std::make_shared<McpProtocol>(core->catalog(),*core,std::move(info));
    HttpLimits limits; limits.max_body = 16u << 10; limits.max_connections = 8;
    m_http = std::make_unique<McpHttpServer>(token,[core,protocol](const PostRequest& r){return protocol->handle_post(r);},limits);
    if (!m_http->start(port,error)) return false;
#ifdef _WIN32
    const auto pid = GetCurrentProcessId();
#else
    const auto pid = getpid();
#endif
    if (!write_discovery(m_datadir,{{"url","http://127.0.0.1:"+std::to_string(m_http->port())+"/mcp"},
                                  {"port",m_http->port()},{"pid",pid},{"version","0.1.0"},{"token",token},
                                  {"scope","existing_plate_selection"}},error,scope)) {m_http->stop(); return false;}
    m_owns_discovery = true;
    refresh(); m_timer.Start(150); return true;
}
void PlateActionEndpoint::stop() {
    wxASSERT(wxIsMainThread());
    m_timer.Stop(); m_core->stop();
    if (m_http) m_http->stop();
    if (m_owns_discovery) {remove_discovery(m_datadir,CredentialScope::PlateActions); m_owns_discovery=false;}
    // Never cancel, select, save, or relinquish a separate slicing endpoint's ownership.
}
}}}
