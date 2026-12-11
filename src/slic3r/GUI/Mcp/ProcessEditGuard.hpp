#pragma once
#include <wx/modalhook.h>
#include <stdexcept>

namespace Slic3r { namespace GUI { namespace Mcp {
// GUI thread, scoped strictly around synchronous native process callbacks. Throw before
// wx increments its modal count or enters a nested event loop. Never auto-answer a dialog.
class ProcessEditDialogGuard final : private wxModalDialogHook {
public:
    ProcessEditDialogGuard() { Register(); }
private:
    int Enter(wxDialog*) override { throw std::runtime_error("process_edit_requires_native_dialog"); }
};
}}}
