#pragma once
#include <memory>
#include <string>
#include <wx/event.h>
#include <wx/timer.h>

namespace Slic3r { namespace GUI { namespace Mcp {
class SliceActionCore;
class McpHttpServer;

class SliceActionEndpoint final : private wxEvtHandler
{
public:
    SliceActionEndpoint();
    ~SliceActionEndpoint();
    bool start(unsigned short port, std::string& error);
    void stop();
private:
    void refresh();
    wxTimer m_timer;
    std::shared_ptr<SliceActionCore> m_core;
    std::unique_ptr<McpHttpServer> m_http;
    std::string m_datadir, m_active;
    bool m_owns_discovery = false, m_refreshing = false;
};
}}}
