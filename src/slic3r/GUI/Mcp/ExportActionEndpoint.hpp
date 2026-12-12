#pragma once
#include <memory>
#include <string>
#include <wx/event.h>
#include <wx/timer.h>

namespace Slic3r { namespace GUI { namespace Mcp {
class ExportActionCore;
class McpHttpServer;

class ExportActionEndpoint final : private wxEvtHandler
{
public:
    ExportActionEndpoint();
    ~ExportActionEndpoint();
    bool start(unsigned short port, const std::string& root, std::string& error);
    void stop();
private:
    void refresh();
    wxTimer m_timer;
    std::shared_ptr<ExportActionCore> m_core;
    std::unique_ptr<McpHttpServer> m_http;
    std::string m_datadir, m_root;
    bool m_owns_discovery = false, m_refreshing = false;
};
}}}
