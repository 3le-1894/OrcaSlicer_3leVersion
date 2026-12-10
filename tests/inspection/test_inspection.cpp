#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include "slic3r/GUI/Mcp/InspectionCore.hpp"
#include "slic3r/GUI/Mcp/McpToken.hpp"

#include <boost/filesystem.hpp>
#include <algorithm>
#include <atomic>
#include <thread>
#ifndef _WIN32
#include <sys/stat.h>
#endif

using namespace Slic3r::GUI;
using namespace Slic3r::GUI::Mcp;
using nlohmann::json;
namespace fs = boost::filesystem;

namespace {
json snapshot()
{
    return {{"app", {{"printer", "Artemis"}, {"connected_printer_name", "Artemis"}}},
            {"plate_count", 2}, {"plates", {{{"id", 1}, {"custom_plate_id", "g10"}, {"custom_plate_inherited", true},
                                             {"custom_plate", {{"material_recipes", {{"PLA", {{"temperature", 60}, {"z_adjustment", -0.025}}}}}}}},
                                            {{"id", 2}, {"custom_plate_id", "pei"}, {"custom_plate_inherited", false}}}},
            {"presets", {{"printer", {{{"name", "Artemis"}}, {{"name", "Hephaestus"}}, {{"name", "Vulcan"}}}},
                          {"process", {{{"name", "quality@Artemis"}, {"alias", "0.16 | Quality PLA | Tuned"}},
                                       {{"name", "quality@Vulcan"}, {"alias", "0.16 | Quality PLA | Tuned"}}}}, {"filament", json::array()}}},
            {"preset_counts", {{"printer", 3}, {"process", 2}, {"filament", 0}}},
            {"settings", {{"printer", {{"nozzle_diameter", "0.4"}, {"printer_access_code", "SECRET"}}},
                           {"process", {{"layer_height", "0.2"}}}, {"project", {{"custom_plate_id", "g10"}}},
                           {"filament", {{{"filament_type", "PLA"}}, {{"filament_type", "ABS"}}}}}}};
}

ToolResult call(InspectionCore& core, const std::string& key, json args = json::object())
{
    NativeCommand requested;
    requested.key = key;
    return core.call(requested, args);
}

json rpc(McpProtocol& protocol, const std::string& name, json arguments = json::object())
{
    const PostReply response = protocol.handle_post({json{{"jsonrpc", "2.0"}, {"id", 1}, {"method", "tools/call"},
                                                          {"params", {{"name", name}, {"arguments", arguments}}}}.dump(), "", "", ""});
    return json::parse(response.body);
}
}

TEST_CASE("Inspection is disabled unless a valid port is explicitly requested", "[Inspection]")
{
    REQUIRE_FALSE(InspectionCore::requested_port(nullptr));
    REQUIRE(*InspectionCore::requested_port("13619") == 13619);
    const auto invalid = GENERATE("", "0", "-1", "65536", "13619x", " 13619", "+13619", "999999999999");
    REQUIRE_THROWS_AS(InspectionCore::requested_port(invalid), std::invalid_argument);
}

TEST_CASE("The sealed catalog exposes exactly four inspection commands", "[Inspection]")
{
    InspectionCore core;
    REQUIRE(core.catalog().sealed());
    REQUIRE(core.catalog().commands().size() == 4);
    for (const auto& c : core.catalog().commands()) {
        REQUIRE(c.read_only);
        REQUIRE(c.idempotent);
        REQUIRE_FALSE(c.open_world);
        REQUIRE(c.guard == GuardClass::Inspect);
        REQUIRE_FALSE(c.run);
    }
}

TEST_CASE("Excluded actions cannot be dispatched directly or through a generic call", "[Inspection][Regression]")
{
    InspectionCore core;
    core.publish(snapshot());
    McpProtocol protocol(core.catalog(), core, {});
    const auto name = GENERATE("settings_set", "preset_select", "preset_save", "printer_send", "printer_job", "script_run",
                               "plugin.call", "action_run", "widget_click", "project_open", "tool_call", "replay_run", "plate_slice");
    REQUIRE(call(core, name, {{"tool", "settings_set"}}).is_error);
    REQUIRE(rpc(protocol, name, {{"tool", "settings_set"}}).contains("error"));
    REQUIRE(rpc(protocol, "app_state", {{"tool", name}}).at("result").at("isError") == true);
}

TEST_CASE("Settings reads reject credentials macros unknown keys and malformed slots", "[Inspection]")
{
    InspectionCore core;
    core.publish(snapshot());
    const auto key = GENERATE("printer_access_code", "print_host", "machine_start_gcode", "custom_plate_profiles", "unknown");
    REQUIRE(call(core, "settings_get", {{"target", "printer"}, {"keys", {key}}}).is_error);
    REQUIRE(call(core, "settings_get", {{"target", "printer"}, {"keys", {"nozzle_diameter"}}, {"slot", 1}}).is_error);
    REQUIRE(call(core, "settings_get", {{"target", "filament"}, {"keys", {"filament_type"}}, {"slot", 0}}).is_error);
    const auto values = call(core, "settings_get", {{"target", "printer"}, {"keys", {"nozzle_diameter"}}});
    REQUIRE_FALSE(values.is_error);
    REQUIRE(values.data.at("values").size() == 1);
    REQUIRE(values.data.dump().find("SECRET") == std::string::npos);
}

TEST_CASE("Cached reads preserve custom plate data and distinguish matching preset labels", "[Inspection]")
{
    InspectionCore core;
    const auto original = snapshot();
    core.publish(original);
    const auto plates = call(core, "plate_list", {{"limit", 1}});
    REQUIRE_FALSE(plates.is_error);
    REQUIRE(plates.data.at("items").size() == 1);
    REQUIRE(plates.data.at("total") == 2);
    REQUIRE(plates.data.at("items")[0] == original.at("plates")[0]);
    const auto presets = call(core, "preset_list", {{"type", "process"}});
    REQUIRE(presets.data.at("items") == original.at("presets").at("process"));
    REQUIRE(call(core, "settings_get", {{"target", "filament"}, {"keys", {"filament_type"}}, {"slot", 2}}).data.at("values").at("filament_type") == "ABS");
    REQUIRE(call(core, "app_state").data.at("printer") == "Artemis");
    REQUIRE(call(core, "plate_list").data.at("items") == original.at("plates"));
    REQUIRE(call(core, "plate_list", {{"limit", 101}}).is_error);
    REQUIRE(call(core, "plate_list", {{"offset", -1}}).is_error);
}

TEST_CASE("Settings key count is enforced at dispatch and through MCP", "[Inspection][Regression]")
{
    InspectionCore core;
    core.publish(snapshot());
    json keys = json::array();
    for (int i = 0; i < 16; ++i)
        keys.push_back("layer_height");
    const json accepted{{"target", "process"}, {"keys", keys}};
    REQUIRE_FALSE(call(core, "settings_get", accepted).is_error);
    keys.push_back("layer_height");
    const json rejected{{"target", "process"}, {"keys", keys}};
    REQUIRE(call(core, "settings_get", rejected).is_error);
    McpProtocol protocol(core.catalog(), core, {});
    REQUIRE(rpc(protocol, "settings_get", rejected).at("result").at("isError") == true);
}

TEST_CASE("Missing stale and invalidated snapshots refuse reads", "[Inspection]")
{
    InspectionCore core;
    REQUIRE(call(core, "app_state").is_error);
    core.publish(snapshot(), InspectionCore::Clock::now() - std::chrono::seconds(6));
    REQUIRE(call(core, "app_state").is_error);
    core.publish(snapshot());
    REQUIRE_FALSE(call(core, "app_state").is_error);
    core.invalidate();
    REQUIRE(call(core, "app_state").is_error);
    auto oversized = snapshot();
    oversized["app"]["large"] = std::string(4u << 20, 'x');
    core.publish(std::move(oversized));
    REQUIRE(call(core, "app_state").is_error);
    core.publish(snapshot());
    core.stop();
    core.publish(snapshot());
    REQUIRE(call(core, "app_state").is_error);
}

TEST_CASE("Parallel reads and publication use consistent snapshots and stop permanently", "[Inspection]")
{
    InspectionCore core;
    core.publish(snapshot());
    std::atomic<int> failed{0};
    std::thread reader([&] {
        for (int i = 0; i < 100; ++i) {
            const auto r = call(core, "plate_list");
            if (r.is_error || r.data.at("items").size() != 2 || !r.data.contains("snapshot_sequence"))
                ++failed;
        }
    });
    for (int i = 0; i < 100; ++i)
        core.publish(snapshot());
    reader.join();
    REQUIRE(failed == 0);
    core.stop();
    REQUIRE(call(core, "app_state").is_error);
}

TEST_CASE("The MCP protocol negotiates and lists only inspection tools", "[Inspection]")
{
    InspectionCore core;
    core.publish(snapshot());
    McpProtocol protocol(core.catalog(), core, {});
    const auto response = protocol.handle_post({R"({"jsonrpc":"2.0","id":1,"method":"initialize","params":{"protocolVersion":"2025-11-25","capabilities":{},"clientInfo":{"name":"test","version":"1"}}})", "", "", ""});
    REQUIRE(response.status == 200);
    REQUIRE(json::parse(response.body).at("result").at("protocolVersion") == "2025-11-25");
    const auto list = protocol.handle_post({R"({"jsonrpc":"2.0","id":2,"method":"tools/list"})", "", "", ""});
    REQUIRE(json::parse(list.body).at("result").at("tools").size() == 4);
    REQUIRE_FALSE(rpc(protocol, "app_state").at("result").contains("isError"));
    REQUIRE(json::parse(protocol.handle_post({"not json", "", "", ""}).body).contains("error"));
    REQUIRE(json::parse(protocol.handle_post({"[]", "", "", ""}).body).contains("error"));
}

TEST_CASE("Modern MCP framing preserves the inspection allowlist and checks headers", "[Inspection]")
{
    InspectionCore core;
    core.publish(snapshot());
    McpProtocol protocol(core.catalog(), core, {});
    const json meta = {{"io.modelcontextprotocol/protocolVersion", kModernVersion}};
    json message{{"jsonrpc", "2.0"}, {"id", 1}, {"method", "tools/list"}, {"params", {{"_meta", meta}}}};
    const auto list = protocol.handle_post({message.dump(), kModernVersion, "tools/list", ""});
    REQUIRE(json::parse(list.body).at("result").at("tools").size() == 4);
    REQUIRE(protocol.handle_post({message.dump(), kModernVersion, "tools/call", ""}).status == 400);
    message["method"] = "tools/call";
    message["params"] = {{"_meta", meta}, {"name", "app_state"}, {"arguments", json::object()}};
    const auto read = protocol.handle_post({message.dump(), kModernVersion, "tools/call", "app_state"});
    REQUIRE(json::parse(read.body).at("result").at("resultType") == "complete");
    message["params"]["name"] = "tool_call";
    message["params"]["arguments"] = {{"tool", "printer_send"}};
    const auto refused = protocol.handle_post({message.dump(), kModernVersion, "tools/call", "tool_call"});
    REQUIRE(json::parse(refused.body).contains("error"));
}

TEST_CASE("Inspection credentials use a separate private namespace", "[Inspection]")
{
    const fs::path dir = fs::temp_directory_path() / fs::unique_path("orca-inspection-%%%%-%%%%");
    fs::create_directory(dir);
    struct Cleanup { fs::path p; ~Cleanup() { fs::remove_all(p); } } cleanup{dir};
    std::string error;
    const auto token = load_or_create_token(dir, error);
    REQUIRE(token.size() == 64);
    REQUIRE(load_or_create_token(dir, error) == token);
    REQUIRE_FALSE(fs::exists(dir / "mcp"));
    REQUIRE(fs::exists(dir / "mcp-inspection" / "token"));
#ifndef _WIN32
    struct stat st;
    REQUIRE(::stat((dir / "mcp-inspection" / "token").string().c_str(), &st) == 0);
    REQUIRE((st.st_mode & 0077) == 0);
    REQUIRE(::chmod((dir / "mcp-inspection" / "token").string().c_str(), 0644) == 0);
    REQUIRE_THROWS(load_or_create_token(dir, error));
#endif
}

TEST_CASE("Simultaneous startups retain one complete persisted token", "[Inspection][Regression]")
{
    const fs::path dir = fs::temp_directory_path() / fs::unique_path("orca-inspection-race-%%%%-%%%%");
    fs::create_directory(dir);
    struct Cleanup { fs::path p; ~Cleanup() { fs::remove_all(p); } } cleanup{dir};
    constexpr int count = 32;
    std::vector<std::string> tokens(count), errors(count);
    std::atomic<int> ready{0};
    std::atomic<bool> go{false};
    std::vector<std::thread> workers;
    for (int i = 0; i < count; ++i)
        workers.emplace_back([&, i] {
            ++ready;
            while (!go.load())
                std::this_thread::yield();
            try {
                tokens[i] = load_or_create_token(dir, errors[i]);
            } catch (const std::exception& e) {
                errors[i] = e.what();
            }
        });
    while (ready.load() != count)
        std::this_thread::yield();
    go = true;
    for (auto& worker : workers)
        worker.join();
    REQUIRE(std::all_of(errors.begin(), errors.end(), [](const auto& e) { return e.empty(); }));
    REQUIRE(tokens.front().size() == 64);
    REQUIRE(std::all_of(tokens.begin(), tokens.end(), [&](const auto& token) { return token == tokens.front(); }));
    std::string error;
    REQUIRE(load_or_create_token(dir, error) == tokens.front());
    REQUIRE(write_private_file(dir / "mcp-inspection/token", "invalid\n", error));
    REQUIRE(load_or_create_token(dir, error).empty());
    REQUIRE_FALSE(error.empty());
}

#ifndef _WIN32
TEST_CASE("Inspection refuses symlinked tokens and shared credential directories", "[Inspection]")
{
    const fs::path dir = fs::temp_directory_path() / fs::unique_path("orca-inspection-%%%%-%%%%");
    fs::create_directory(dir);
    struct Cleanup { fs::path p; ~Cleanup() { fs::remove_all(p); } } cleanup{dir};
    const auto private_dir = mcp_dir(dir);
    fs::create_symlink(dir / "outside", private_dir / "token");
    std::string error;
    REQUIRE_THROWS(load_or_create_token(dir, error));
    REQUIRE_FALSE(fs::exists(dir / "outside"));
    fs::remove(private_dir / "token");
    REQUIRE(::chmod(private_dir.string().c_str(), 0777) == 0);
    REQUIRE_THROWS(load_or_create_token(dir, error));
    REQUIRE_FALSE(fs::exists(private_dir / "token"));
}
#endif
