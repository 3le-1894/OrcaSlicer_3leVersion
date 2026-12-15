#include <catch2/catch_test_macros.hpp>

#include <chrono>
#include <future>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include <wx/string.h>

#include "slic3r/GUI/Jobs/BoostThreadWorker.hpp"
#include "slic3r/GUI/Jobs/Job.hpp"
#include "slic3r/GUI/Jobs/ProgressIndicator.hpp"
#include "slic3r/GUI/Jobs/Worker.hpp"
#include "slic3r/Utils/CalibUtils.hpp"

using Slic3r::ProgressIndicator;
using Slic3r::GUI::BoostThreadWorker;
using Slic3r::GUI::Job;
using Slic3r::GUI::queue_job;

namespace {

class RecordingProgressIndicator : public ProgressIndicator
{
public:
    struct Call
    {
        std::string     name;
        std::thread::id thread;
    };

    void clear_percent() override { record("clear_percent"); }

    void show_error_info(wxString msg, int code, wxString description, wxString extra) override
    {
        error_message = msg;
        error_code = code;
        error_description = description;
        error_extra = extra;
        record("show_error_info");
    }

    wxString error_message, error_description, error_extra;
    int error_code = 0;

    void set_range(int range) override { m_range = range; }
    void set_cancel_callback(CancelFn /*fn*/ = CancelFn()) override {}
    void set_progress(int /*pr*/) override { record("set_progress"); }
    void set_status_text(const char * /*txt*/) override { record("set_status_text"); }
    int  get_range() const override { return m_range; }

    std::vector<Call> calls() const
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        return m_calls;
    }

private:
    void record(std::string name)
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_calls.push_back(Call{std::move(name), std::this_thread::get_id()});
    }

    mutable std::mutex m_mutex;
    std::vector<Call>  m_calls;
    int                m_range = 0;
};

} // namespace

TEST_CASE("A job's calls to its progress indicator run on the main thread", "[JobWorker]")
{
    auto indicator = std::make_shared<RecordingProgressIndicator>();

    std::thread::id job_thread;
    {
        BoostThreadWorker worker{indicator, "test_worker"};

        REQUIRE(queue_job(worker, [&job_thread](Job::Ctl &ctl) {
            job_thread = std::this_thread::get_id();
            ctl.update_status(50, "sending");
            ctl.clear_percent();
            ctl.show_error_info("send failed", 7, "description", "extra");
        }));

        // Waiting for the finalize message also delivers everything queued before it.
        REQUIRE(worker.wait_for_current_job(10000));
    }

    REQUIRE(job_thread != std::this_thread::get_id());

    const std::vector<RecordingProgressIndicator::Call> calls = indicator->calls();

    std::vector<std::string> names;
    for (const auto &call : calls) {
        names.push_back(call.name);
        REQUIRE(call.thread == std::this_thread::get_id());
    }

    REQUIRE(names == std::vector<std::string>{"set_progress", "set_status_text", "clear_percent", "show_error_info"});
}

TEST_CASE("Queued error callbacks retain their original string values", "[JobWorker]")
{
    auto indicator = std::make_shared<RecordingProgressIndicator>();
    std::promise<void> queued;
    auto done = queued.get_future();
    BoostThreadWorker worker{indicator};
    REQUIRE(queue_job(worker, [&queued](Job::Ctl &ctl) {
        std::string message = "original message";
        std::string description = "original description";
        std::string extra = "original extra";
        ctl.show_error_info(message, 23, description, extra);
        message = description = extra = "replaced";
        queued.set_value();
    }));
    REQUIRE(done.wait_for(std::chrono::seconds(10)) == std::future_status::ready);
    REQUIRE(worker.wait_for_idle(10000));
    REQUIRE(indicator->error_message == wxString("original message"));
    REQUIRE(indicator->error_description == wxString("original description"));
    REQUIRE(indicator->error_extra == wxString("original extra"));
    REQUIRE(indicator->error_code == 23);
}

TEST_CASE("A worker without a progress indicator still completes", "[JobWorker]")
{
    bool finalized = false;
    BoostThreadWorker worker{std::shared_ptr<ProgressIndicator>{}};
    REQUIRE(queue_job(worker, [](Job::Ctl &ctl) {
        ctl.clear_percent();
        ctl.show_error_info("error", 1, "description", "extra");
    }, [&finalized](bool, std::exception_ptr &) { finalized = true; }));
    REQUIRE(worker.wait_for_idle(10000));
    REQUIRE(finalized);
}

TEST_CASE("Worker destruction releases a job waiting on a main thread callback", "[JobWorker]")
{
    std::promise<void> queued;
    auto done = queued.get_future();
    bool delivered = false;
    bool completed = false;
    std::thread::id callback_thread;
    {
        BoostThreadWorker worker{std::shared_ptr<ProgressIndicator>{}};
        REQUIRE(queue_job(worker, [&](Job::Ctl &ctl) {
            auto callback = ctl.call_on_main_thread([&] {
                delivered = true;
                callback_thread = std::this_thread::get_id();
            });
            queued.set_value();
            callback.wait();
            completed = true;
        }));
        REQUIRE(done.wait_for(std::chrono::seconds(10)) == std::future_status::ready);
    }
    REQUIRE(delivered);
    REQUIRE(completed);
    REQUIRE(callback_thread == std::this_thread::get_id());
}

TEST_CASE("Stopping calibration releases its worker and drains callbacks before controls expire", "[JobWorker][CalibrationWorker]")
{
    using Slic3r::GUI::CalibUtils;
    REQUIRE_FALSE(CalibUtils::print_worker);
    CalibUtils::stop_print_worker();
    auto indicator = std::make_shared<RecordingProgressIndicator>();
    std::promise<void> started;
    auto ready = started.get_future();
    bool controls_alive = true;
    bool callback_saw_live_controls = false;
    bool canceled = false;
    bool pending_ran = false;
    bool reentrant_stop_completed = false;
    bool next_completed = false;
    std::thread::id finalize_thread;
    // On an assertion failure, stop the worker before its captured state expires.
    struct Cleanup { ~Cleanup() { CalibUtils::print_worker.reset(); } } cleanup;
    CalibUtils::print_worker = std::make_unique<BoostThreadWorker>(indicator);
    REQUIRE(queue_job(*CalibUtils::print_worker, [&](Job::Ctl &ctl) {
        ctl.clear_percent();
        ctl.call_on_main_thread([&] { callback_saw_live_controls = controls_alive; });
        started.set_value();
        while (!ctl.was_canceled())
            std::this_thread::yield();
    }, [&](bool was_canceled, std::exception_ptr &) {
        canceled = was_canceled;
        finalize_thread = std::this_thread::get_id();
        // reset() empties the global pointer before draining the old worker.
        if (!CalibUtils::print_worker) {
            CalibUtils::stop_print_worker();
            reentrant_stop_completed = true;
        }
    }));
    REQUIRE(ready.wait_for(std::chrono::seconds(10)) == std::future_status::ready);
    REQUIRE(queue_job(*CalibUtils::print_worker, [&](Job::Ctl &) { pending_ran = true; }));
    CalibUtils::stop_print_worker();
    controls_alive = false;
    CHECK_FALSE(CalibUtils::print_worker);
    CHECK(canceled);
    CHECK_FALSE(pending_ran);
    CHECK(callback_saw_live_controls);
    CHECK(reentrant_stop_completed);
    CHECK(finalize_thread == std::this_thread::get_id());
    for (const auto &call : indicator->calls())
        CHECK(call.thread == std::this_thread::get_id());
    CalibUtils::stop_print_worker();

    // A later calibration gets a fresh worker rather than the canceled instance.
    CalibUtils::print_worker = std::make_unique<BoostThreadWorker>(indicator);
    REQUIRE(queue_job(*CalibUtils::print_worker, [&](Job::Ctl &) { next_completed = true; }));
    REQUIRE(CalibUtils::print_worker->wait_for_idle(10000));
    CalibUtils::stop_print_worker();
    CHECK(next_completed);
    CHECK_FALSE(CalibUtils::print_worker);
}

TEST_CASE("A worker destroyed with a call still queued delivers it", "[JobWorker]")
{
    auto indicator = std::make_shared<RecordingProgressIndicator>();

    {
        std::promise<void> job_done;
        std::future<void>  done = job_done.get_future();

        BoostThreadWorker worker{indicator, "test_worker"};

        REQUIRE(queue_job(worker, [&job_done](Job::Ctl &ctl) {
            ctl.clear_percent();
            job_done.set_value();
        }));

        // Nothing drains the worker's queue before the destructor, so the job signals
        // through its own promise.
        REQUIRE(done.wait_for(std::chrono::seconds(10)) == std::future_status::ready);
    }

    const std::vector<RecordingProgressIndicator::Call> calls = indicator->calls();

    REQUIRE(calls.size() == 1);
    REQUIRE(calls.front().name == "clear_percent");
    REQUIRE(calls.front().thread == std::this_thread::get_id());
}
