#pragma once

#include <wx/dialog.h>
#include <wx/modalhook.h>
#include <wx/toplevel.h>

namespace Slic3r { namespace GUI { namespace Mcp {

// GUI thread only. Native GTK wxMessageDialog runs its own gtk loop without setting
// wxDialog::IsModal(); its framework hook still contributes to the global modal count.
inline bool native_modal_open()
{
    if (wxModalDialogHook::GetOpenCount() > 0)
        return true;
    for (auto* window : wxTopLevelWindows)
        if (const auto* dialog = dynamic_cast<wxDialog*>(window); dialog && dialog->IsModal())
            return true;
    return false;
}

}}}
