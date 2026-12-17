#pragma once

#include <string_view>
#include <utility>

namespace Slic3r::GUI {

enum class LanConnectionStage { Accepted, DisconnectFailed, ConnectFailed };

struct LanConnectionResult {
    LanConnectionStage stage;
    int code;
};

// A successful return only means the request was accepted. The SDK reports
// connection success or failure separately.
template<class Disconnect, class Connect, class SetPending>
LanConnectionResult start_lan_connection(bool disconnect_first, Disconnect disconnect, Connect connect, SetPending set_pending)
{
    if (disconnect_first) {
        const int code = disconnect();
        if (code != 0)
            return {LanConnectionStage::DisconnectFailed, code};
    }

    const int code = connect();
    set_pending(code == 0);
    return {code == 0 ? LanConnectionStage::Accepted : LanConnectionStage::ConnectFailed, code};
}

template<class IsClosing, class Enqueue, class Deliver>
void queue_local_connection_callback(IsClosing is_closing, Enqueue enqueue, Deliver deliver)
{
    if (is_closing())
        return;
    enqueue([is_closing, deliver = std::move(deliver)] {
        if (!is_closing())
            deliver();
    });
}

inline bool is_current_local_connection_callback(bool lan_printer, std::string_view selected, std::string_view reported)
{
    // Cloud printer events also support LAN printing from the send dialog.
    return !lan_printer || selected == reported;
}

} // namespace Slic3r::GUI
