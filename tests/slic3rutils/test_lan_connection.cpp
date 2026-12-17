#include <catch2/catch_test_macros.hpp>

#include "slic3r/GUI/DeviceCore/LanConnection.hpp"

#include <functional>
#include <string>
#include <vector>

using namespace Slic3r::GUI;

TEST_CASE("A rejected LAN disconnect prevents the next connection", "[lan_connection]")
{
    bool connect_called = false;
    bool pending_written = false;

    const auto result = start_lan_connection(true, [] { return -3; },
        [&] { connect_called = true; return 0; },
        [&](bool) { pending_written = true; });

    CHECK(result.stage == LanConnectionStage::DisconnectFailed);
    CHECK(result.code == -3);
    CHECK_FALSE(connect_called);
    CHECK_FALSE(pending_written);
}

TEST_CASE("A rejected LAN connect clears the pending flag", "[lan_connection]")
{
    bool pending = true;
    bool disconnect_called = false;
    const auto result = start_lan_connection(false,
        [&] { disconnect_called = true; return 0; }, [] { return -2; },
        [&](bool value) { pending = value; });

    CHECK_FALSE(disconnect_called);
    CHECK(result.stage == LanConnectionStage::ConnectFailed);
    CHECK(result.code == -2);
    CHECK_FALSE(pending);
}

TEST_CASE("LAN connection is accepted after disconnect and before marking it pending", "[lan_connection]")
{
    std::vector<std::string> calls;
    const auto result = start_lan_connection(true,
        [&] { calls.emplace_back("disconnect"); return 0; },
        [&] { calls.emplace_back("connect"); return 0; },
        [&](bool pending) { calls.emplace_back(pending ? "pending" : "idle"); });

    CHECK(result.stage == LanConnectionStage::Accepted);
    CHECK(result.code == 0);
    CHECK(calls == std::vector<std::string>{"disconnect", "connect", "pending"});
}

TEST_CASE("LAN callback identity is checked when the queued event is delivered", "[lan_connection]")
{
    std::vector<std::function<void()>> queue;
    std::vector<std::string> delivered;
    std::string selected = "first";
    const auto post = [&](std::string sender, std::string event, bool lan_printer) {
        queue_local_connection_callback([] { return false; },
            [&](auto deliver) { queue.emplace_back(std::move(deliver)); },
            [&, sender, event, lan_printer] {
                if (is_current_local_connection_callback(lan_printer, selected, sender))
                    delivered.push_back(event);
            });
    };

    post("first", "old success", true);
    post("first", "old failure", true);
    post("first", "old loss", true);
    post("second", "current success", true);
    post("cloud", "cloud printer LAN print callback", false);
    selected = "second";
    CHECK(delivered.empty());

    for (const auto& deliver : queue)
        deliver();

    CHECK(delivered == std::vector<std::string>{"current success", "cloud printer LAN print callback"});
}

TEST_CASE("A LAN callback does not queue work during shutdown", "[lan_connection]")
{
    bool queued = false;
    bool delivered = false;
    queue_local_connection_callback([] { return true; },
        [&](auto) { queued = true; }, [&] { delivered = true; });

    CHECK_FALSE(queued);
    CHECK_FALSE(delivered);
}

TEST_CASE("A queued LAN callback does not deliver after shutdown starts", "[lan_connection]")
{
    std::function<void()> queued;
    bool closing = false;
    bool delivered = false;
    queue_local_connection_callback([&] { return closing; },
        [&](auto work) { queued = std::move(work); }, [&] { delivered = true; });

    REQUIRE(queued);
    closing = true;
    queued();
    CHECK_FALSE(delivered);
}
