#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include "slic3r/GUI/Mcp/SliceActionCore.hpp"
#include "slic3r/GUI/Mcp/McpToken.hpp"
#include <boost/filesystem.hpp>
#include <thread>
#include <vector>
#ifdef _WIN32
#include <windows.h>
#else
#include <unistd.h>
#endif

using namespace Slic3r::GUI::Mcp;
using Slic3r::GUI::ToolResult;
using nlohmann::json;
namespace {
ToolResult call(SliceActionCore& core, const char* key, json args = json::object())
{
    Slic3r::GUI::NativeCommand command; command.key = key;
    return core.call(command, args);
}
json request(std::string id = "one", int plate = 1, uint64_t revision = 4)
{
    return {{"request_id", id}, {"plate", plate}, {"context", "session:" + std::to_string(revision)}};
}
json status(SliceActionCore& c, const char* id = "one") { return call(c, "slice_job_status", {{"job", id}}).data; }
}

TEST_CASE("slicing is off without a separate explicit valid port", "[SliceActions]")
{
    REQUIRE_FALSE(SliceActionCore::requested_port(nullptr));
    REQUIRE(*SliceActionCore::requested_port("13620") == 13620);
    const auto invalid = GENERATE("", "0", "65536", "-1", " 13620", "13620x");
    REQUIRE_THROWS_AS(SliceActionCore::requested_port(invalid), std::invalid_argument);
}

TEST_CASE("only a matching worker completion can succeed an owned slice", "[SliceActions][Regression]")
{
    SliceOwner owner;
    owner.begin(); owner.started(42);
    owner.complete(0, true, false); // Synthetic UI completion.
    REQUIRE(owner.result().state == SliceState::Running);
    owner.complete(41, true, false); // A prior run's queued event.
    REQUIRE(owner.result().state == SliceState::Running);
    owner.complete(42, true, false);
    REQUIRE(owner.result().state == SliceState::Succeeded);
    owner.changed(); owner.complete(43, false, true);
    REQUIRE(owner.result().state == SliceState::Succeeded);
}

TEST_CASE("the action catalog exposes four narrow tools with accurate mutation annotations", "[SliceActions]")
{
    SliceActionCore c("session");
    REQUIRE(c.catalog().sealed()); REQUIRE(c.catalog().commands().size() == 4);
    for (const auto& command : c.catalog().commands()) {
        const bool read = command.key == "slice_context" || command.key == "slice_job_status";
        REQUIRE(command.read_only == read);
        REQUIRE_FALSE(command.open_world);
        REQUIRE_FALSE(command.run);
        REQUIRE_FALSE(command.journal);
    }
}

TEST_CASE("reusing a validated slice is reported without claiming a newly successful run", "[SliceActions]")
{
    SliceOwner owner; owner.begin(); owner.finish(SliceState::AlreadySliced, "no_new_native_run");
    REQUIRE(owner.result().state == SliceState::AlreadySliced); REQUIRE(owner.result().run == 0);
    owner.complete(3, true, false); REQUIRE(owner.result().state == SliceState::AlreadySliced);
}

TEST_CASE("project updates relinquish ownership and cannot cancel a replacement run", "[SliceActions][Regression]")
{
    SliceOwner owner; const auto before = owner.revision();
    owner.begin(); owner.started(1); owner.changed();
    REQUIRE(owner.revision() > before);
    REQUIRE(owner.result().state == SliceState::Superseded);
    REQUIRE_FALSE(owner.owns(1)); REQUIRE_FALSE(owner.owns(2));
    owner.complete(1, true, false);
    REQUIRE(owner.result().state == SliceState::Superseded);
}

TEST_CASE("native failures and cancellation keep their terminal outcomes", "[SliceActions]")
{
    const bool cancelled = GENERATE(false, true);
    SliceOwner owner; owner.begin(); owner.started(7); owner.complete(7, false, cancelled);
    REQUIRE(owner.result().state == (cancelled ? SliceState::Cancelled : SliceState::Failed));
    owner.complete(7, true, false);
    REQUIRE(owner.result().state == (cancelled ? SliceState::Cancelled : SliceState::Failed));
}

TEST_CASE("a cancel request waits for the matching worker outcome even after stop sees idle", "[SliceActions][Regression]")
{
    const bool cancelled = GENERATE(false, true);
    const auto now = SliceOwner::Clock::now();
    SliceOwner owner; owner.begin(); owner.started(42);
    owner.request_cancel(); owner.request_cancel();
    REQUIRE(owner.result().state == SliceState::Cancelling);
    REQUIRE_FALSE(slice_terminal(owner.result().state));
    // The worker either completed before stop acquired its mutex, or really cancelled.
    // Both leave the worker idle while the stamped wx event is still pending.
    owner.observe(42, false, now);
    REQUIRE(owner.result().state == SliceState::AwaitingCompletion);
    REQUIRE_FALSE(slice_terminal(owner.result().state));
    owner.complete(42, !cancelled, cancelled);
    REQUIRE(owner.result().state == (cancelled ? SliceState::Cancelled : SliceState::Succeeded));
    owner.request_cancel(); owner.complete(42, cancelled, !cancelled);
    REQUIRE(owner.result().state == (cancelled ? SliceState::Cancelled : SliceState::Succeeded));
}

TEST_CASE("a lost completion is uncertain and a replacement run never remains owned", "[SliceActions][Regression]")
{
    const auto now = SliceOwner::Clock::now();
    SliceOwner owner; owner.begin(); owner.started(9); owner.request_cancel();
    owner.observe(9, false, now);
    owner.observe(9, false, now + SliceOwner::completion_grace);
    REQUIRE(owner.result().state == SliceState::Indeterminate);
    owner.complete(9, true, false); REQUIRE(owner.result().state == SliceState::Indeterminate);
    owner.begin(); owner.started(10); owner.request_cancel(); owner.observe(11, true, now);
    REQUIRE(owner.result().state == SliceState::Superseded);
    REQUIRE_FALSE(owner.owns(10)); REQUIRE_FALSE(owner.owns(11));
}

TEST_CASE("an accepted request queues once and a retry recovers its job", "[SliceActions][Regression]")
{
    SliceActionCore c("session"); c.publish({4, 1, {}});
    REQUIRE_FALSE(call(c, "plate_slice", request()).is_error);
    REQUIRE(call(c, "plate_slice", request()).data.at("state") == "queued");
    REQUIRE(call(c, "plate_slice", request("two")).is_error);
    auto start = c.take_start(); REQUIRE(start);
    REQUIRE(start->plate == 1); REQUIRE(start->revision == 4);
    REQUIRE_FALSE(c.take_start());
    c.update("one", {SliceState::Running, {}, 17});
    c.invalidate(); // HTTP retry still recovers a possibly started action.
    REQUIRE(call(c, "plate_slice", request()).data.at("state") == "running");
    c.update("one", {SliceState::Succeeded, {}, 17});
    c.update("one", {SliceState::Failed, "late", 17});
    REQUIRE(status(c).at("state") == "succeeded");
}

TEST_CASE("duplicate IDs cannot change a slice target or context", "[SliceActions]")
{
    SliceActionCore c("session"); c.publish({4, 1, {}});
    REQUIRE_FALSE(call(c, "plate_slice", request()).is_error);
    REQUIRE(call(c, "plate_slice", request("one", 2)).is_error);
    REQUIRE(call(c, "plate_slice", request("one", 1, 5)).is_error);
    REQUIRE(c.take_start()->plate == 1);
}

TEST_CASE("stale or unavailable GUI context never queues or starts work", "[SliceActions]")
{
    SliceActionCore c("session");
    REQUIRE(call(c, "plate_slice", request()).is_error);
    c.publish({4, 1, {}}, SliceActionCore::Clock::now() - std::chrono::seconds(6));
    REQUIRE(call(c, "plate_slice", request()).is_error);
    c.publish({4, 1, {}});
    REQUIRE_FALSE(call(c, "plate_slice", request()).is_error);
    c.invalidate(); REQUIRE_FALSE(c.take_start());
    c.publish({4, 1, {}}); REQUIRE(c.take_start());
}

TEST_CASE("queued context changes are rejected again on the UI thread", "[SliceActions][Regression]")
{
    SliceActionCore c("session"); c.publish({4, 1, {}});
    REQUIRE_FALSE(call(c, "plate_slice", request()).is_error);
    const auto changed = GENERATE(SliceContext{5, 1, {}}, SliceContext{4, 2, {}}, SliceContext{4, 1, "native_busy"});
    c.publish(changed);
    REQUIRE_FALSE(c.take_start());
    REQUIRE(status(c).at("state") == "superseded");
}

TEST_CASE("a blocked queued request expires without ever running", "[SliceActions]")
{
    SliceActionCore c("session"); auto now = SliceActionCore::Clock::now(); c.publish({4, 1, {}}, now);
    REQUIRE_FALSE(call(c, "plate_slice", request()).is_error);
    c.invalidate(now + std::chrono::seconds(11));
    c.publish({4, 1, {}});
    REQUIRE_FALSE(c.take_start());
    REQUIRE(status(c).at("code") == "queue_expired_not_started");
}

TEST_CASE("each native refusal blocks action admission", "[SliceActions]")
{
    const auto code = GENERATE("native_busy", "native_update_pending", "empty_plate", "fff_project_required", "editing_in_progress",
                               "broken_filament_identity", "native_validation_error", "configured_processing_hooks_unsupported");
    SliceActionCore c("session"); c.publish({4, 1, code});
    REQUIRE(call(c, "slice_context").data.at("refusal") == code);
    REQUIRE(call(c, "plate_slice", request()).is_error);
    REQUIRE_FALSE(c.take_start());
}

TEST_CASE("only endpoint owned jobs can be cancelled", "[SliceActions]")
{
    SliceActionCore c("session"); c.publish({4, 1, {}});
    REQUIRE(call(c, "slice_job_cancel", {{"job", "manual-or-companion"}}).is_error);
    REQUIRE_FALSE(c.take_cancel());
    REQUIRE_FALSE(call(c, "plate_slice", request()).is_error);
    REQUIRE(call(c, "slice_job_cancel", {{"job", "one"}}).data.at("state") == "cancelled");
    REQUIRE_FALSE(c.take_start()); REQUIRE_FALSE(c.take_cancel());
    REQUIRE_FALSE(call(c, "plate_slice", request("two")).is_error);
    REQUIRE(c.take_start()); c.update("two", {SliceState::Running, {}, 21});
    REQUIRE_FALSE(call(c, "slice_job_cancel", {{"job", "two"}}).is_error);
    REQUIRE(*c.take_cancel() == "two");
    c.update("two", {SliceState::Cancelled, {}, 21}); REQUIRE_FALSE(c.take_cancel());
}

TEST_CASE("shutdown does not claim running native work was cancelled", "[SliceActions]")
{
    const bool started = GENERATE(false, true);
    SliceActionCore c("session"); c.publish({4, 1, {}});
    REQUIRE_FALSE(call(c, "plate_slice", request()).is_error);
    if (started) REQUIRE(c.take_start());
    c.stop(); REQUIRE_FALSE(c.take_start()); REQUIRE_FALSE(c.take_cancel());
    REQUIRE(call(c, "plate_slice", request()).is_error);
    REQUIRE(call(c, "slice_job_status", {{"job", "one"}}).is_error);
}

TEST_CASE("uncertain execution prevents a second action in the session", "[SliceActions]")
{
    SliceActionCore c("session"); c.publish({4, 1, {}});
    REQUIRE_FALSE(call(c, "plate_slice", request()).is_error); REQUIRE(c.take_start());
    c.update("one", {SliceState::Indeterminate, "exception", 0}); c.publish({4, 1, {}});
    REQUIRE(call(c, "plate_slice", request("two")).is_error);
    REQUIRE(call(c, "plate_slice", request()).data.at("state") == "indeterminate");
}

TEST_CASE("the slice catalog rejects generic actions and bounds strings at dispatch", "[SliceActions]")
{
    SliceActionCore c("session"); c.publish({4, 1, {}});
    for (const auto key : {"project_export", "script_run", "settings_set", "printer_send", "tool_call", "app_state"})
        REQUIRE(call(c, key).is_error);
    for (const auto bad : {json{{"request_id", "one"}, {"plate", 0}, {"context", "session:4"}},
                           json{{"request_id", "one"}, {"plate", 1}, {"context", "session:4"}, {"all", true}},
                           json{{"request_id", ""}, {"plate", 1}, {"context", "session:4"}},
                           request(std::string(65, 'x'))})
        REQUIRE(call(c, "plate_slice", bad).is_error);
    REQUIRE_FALSE(c.take_start());
    REQUIRE(call(c, "plate_slice", request("one", 2)).is_error);
}

TEST_CASE("concurrent retries reserve exactly one slice", "[SliceActions]")
{
    SliceActionCore c("session"); c.publish({4, 1, {}});
    std::vector<ToolResult> results(16); std::vector<std::thread> threads;
    for (size_t i = 0; i < results.size(); ++i)
        threads.emplace_back([&, i] { results[i] = call(c, "plate_slice", request()); });
    for (auto& t : threads) t.join();
    for (const auto& r : results) REQUIRE_FALSE(r.is_error);
    REQUIRE(c.take_start()); REQUIRE_FALSE(c.take_start());
}

TEST_CASE("bounded history retains duplicate protection instead of evicting jobs", "[SliceActions]")
{
    SliceActionCore c("session");
    for (size_t i = 0; i < SliceActionCore::max_jobs; ++i) {
        c.publish({4, 1, {}}); const auto id = std::to_string(i);
        REQUIRE_FALSE(call(c, "plate_slice", request(id)).is_error);
        REQUIRE_FALSE(call(c, "slice_job_cancel", {{"job", id}}).is_error);
    }
    REQUIRE(call(c, "plate_slice", request("overflow")).is_error);
    REQUIRE(call(c, "plate_slice", request("0")).data.at("state") == "cancelled");
}

TEST_CASE("inspection and action credentials and discovery stay separate", "[SliceActions][Regression]")
{
    namespace fs = boost::filesystem;
    const auto dir = fs::temp_directory_path() / fs::unique_path("orca-slice-%%%%-%%%%"); fs::create_directory(dir);
    struct Cleanup { fs::path path; ~Cleanup() { fs::remove_all(path); } } cleanup{dir};
    std::string error;
    const auto inspection = load_or_create_token(dir, error);
    const auto actions = load_or_create_token(dir, error, CredentialScope::SliceActions);
    REQUIRE(inspection.size() == 64); REQUIRE(actions.size() == 64); REQUIRE(actions != inspection);
    REQUIRE(load_or_create_token(dir, error) == inspection);
    REQUIRE(load_or_create_token(dir, error, CredentialScope::SliceActions) == actions);
    REQUIRE(write_discovery(dir, {{"scope", "inspection"}}, error));
#ifdef _WIN32
    const int pid = int(GetCurrentProcessId());
#else
    const int pid = int(getpid());
#endif
    REQUIRE(write_discovery(dir, {{"scope", "slice"}, {"pid", pid}}, error, CredentialScope::SliceActions));
    remove_discovery(dir, CredentialScope::SliceActions);
    REQUIRE(load_discovery(dir).at("scope") == "inspection");
    REQUIRE(load_discovery(dir, CredentialScope::SliceActions).is_null());
}
