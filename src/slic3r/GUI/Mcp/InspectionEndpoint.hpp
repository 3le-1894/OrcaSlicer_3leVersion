#pragma once

#include <memory>
#include <string>
#include <wx/event.h>
#include <wx/timer.h>

namespace Slic3r { namespace GUI { namespace Mcp {
class InspectionCore;
class McpHttpServer;

// Owned by GUI_App. Only its timer reads GUI state; HTTP handlers own the independent cache.
class InspectionEndpoint final : private wxEvtHandler
{
public:
    InspectionEndpoint();
    ~InspectionEndpoint();
    bool start(unsigned short port, std::string& error);
    void stop();

private:
    void refresh();
    wxTimer m_timer;
    std::shared_ptr<InspectionCore> m_core;
    std::unique_ptr<McpHttpServer> m_http;
    std::string m_datadir;
    bool m_owns_discovery = false;
};
}}}
