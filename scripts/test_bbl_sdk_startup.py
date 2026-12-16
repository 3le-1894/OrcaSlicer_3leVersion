"""Compile the production SDK startup block with offline cloud/SDK adapters.

The GUI setup excerpt, NetworkAgent dispatch/lookup methods, telemetry policy and
BBLCloudServiceAgent wrappers are extracted from the selected source tree. No
vendor library, application profile, wx event loop or real network is used.
"""
from pathlib import Path
import argparse
import hashlib
import json
import os
import subprocess
import tempfile


def function(text, signature):
    start = text.index(signature)
    left = text.index("{", start)
    depth, end = 1, left + 1
    while depth:
        depth += (text[end] == "{") - (text[end] == "}")
        end += 1
    return text[start:end]


PRELUDE = r'''
#include <algorithm>
#include <iostream>
#include <map>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>
namespace Slic3r {
const std::string ORCA_CLOUD_PROVIDER = "orca", BBL_CLOUD_PROVIDER = "bbl";
struct State {
    int identity = 0, starts = 0, creates = 0, configs = 0, logs = 0, certs = 0;
    int countries = 0, headers = 0, disables = 0, removals = 0, callbacks = 0;
    int other_starts = 0, result = 0;
    bool loaded = true, has_agent = true, create_succeeds = true, functions = true;
    std::vector<std::string> events;
} state;
unsigned checks = 0;
void check(bool ok, const char* message) {
    ++checks;
    if (!ok) throw std::runtime_error(message);
}
void sdk(void* agent, const char* event) {
    check(agent == &state.identity, "SDK identity changed");
    state.events.emplace_back(event);
}
int sdk_start(void* agent) { sdk(agent, "start"); ++state.starts; return state.result; }
int sdk_config(void* agent, std::string path) {
    sdk(agent, "config"); check(path == "fixture-config", "config path changed");
    ++state.configs; return 0;
}
int sdk_log(void* agent) { sdk(agent, "log"); ++state.logs; return 0; }
int sdk_cert(void* agent, std::string folder, std::string file) {
    sdk(agent, "cert"); check(folder == "fixture-resources/cert", "cert folder changed");
    check(file == "slicer_base64.cer", "certificate changed"); ++state.certs; return 0;
}
int sdk_country(void* agent, std::string country) {
    sdk(agent, "country"); check(country == "fixture-country", "country changed");
    ++state.countries; return 0;
}
using Headers = std::map<std::string, std::string>;
int sdk_headers(void* agent, Headers headers) {
    sdk(agent, "headers"); check(headers == Headers{{"fixture", "header"}}, "headers changed");
    ++state.headers; return 0;
}
int sdk_track(void* agent, bool enabled) {
    sdk(agent, "disable"); check(!enabled, "telemetry enabled"); ++state.disables; return 0;
}
int sdk_remove(void* agent) { sdk(agent, "remove"); ++state.removals; return 0; }
struct BBLNetworkPlugin {
    static BBLNetworkPlugin& instance() { static BBLNetworkPlugin plugin; return plugin; }
    bool is_loaded() const { return state.loaded; }
    bool has_agent() const { return state.has_agent; }
    void* get_agent() const { return has_agent() ? &state.identity : nullptr; }
    void create_agent(const std::string& path) {
        check(path == "fixture-config", "create path changed");
        ++state.creates; state.has_agent = state.create_succeeds;
    }
    auto get_start() { return state.functions ? sdk_start : nullptr; }
    auto get_set_config_dir() { return state.functions ? sdk_config : nullptr; }
    auto get_init_log() { return state.functions ? sdk_log : nullptr; }
    auto get_set_cert_file() { return state.functions ? sdk_cert : nullptr; }
    auto get_set_country_code() { return state.functions ? sdk_country : nullptr; }
    auto get_set_extra_http_header() { return state.functions ? sdk_headers : nullptr; }
    auto get_track_enable() { return state.functions ? sdk_track : nullptr; }
    auto get_track_remove_files() { return state.functions ? sdk_remove : nullptr; }
};
struct ICloudServiceAgent {
    virtual ~ICloudServiceAgent() = default;
    virtual int set_config_dir(std::string) { return 0; }
    virtual int init_log() { return 0; }
    virtual int set_cert_file(std::string, std::string) { return 0; }
    virtual int set_country_code(std::string) { return 0; }
    virtual int start() { ++state.other_starts; return 0; }
    virtual int track_enable(bool) { return 0; }
    virtual int track_remove_files() { return 0; }
};
struct BBLCloudServiceAgent : ICloudServiceAgent {
    bool m_enable_track = true;
    int set_config_dir(std::string) override;
    int init_log() override;
    int set_cert_file(std::string, std::string) override;
    int set_country_code(std::string) override;
    int start() override;
    int set_extra_http_header();
    int track_enable(bool) override;
    int track_remove_files() override;
    Headers get_extra_header() { return {{"fixture", "header"}}; }
};
struct NetworkAgent {
    std::map<std::string, std::shared_ptr<ICloudServiceAgent>> m_cloud_agents;
    bool enable_track = true;
    std::shared_ptr<ICloudServiceAgent> get_cloud_agent(const std::string& = ORCA_CLOUD_PROVIDER) const;
    int set_config_dir(std::string);
    int init_log();
    int set_cert_file(std::string, std::string);
    int set_country_code(std::string);
    int start();
    int track_enable(bool);
    int track_remove_files();
};
struct Config { std::string get_country_code() { return "fixture-country"; } };
std::string resources_dir() { return "fixture-resources"; }
struct GUI_App {
    NetworkAgent network;
    NetworkAgent* m_agent = &network;
    Config config;
    Config* app_config = &config;
    bool m_networking_need_update = false;
    void init_networking_callbacks() { ++state.callbacks; state.events.emplace_back("callbacks"); }
    void check_track_enable();
    void setup(bool should_load_networking_plugin);
};
'''

CASES = r'''
}
using namespace Slic3r;
struct Scenario {
    const char* name;
    bool registered, existing, loaded = true, create_succeeds = true;
    bool should_load = true, needs_update = false, facade = true, functions = true;
    int start_result = 0;
    int starts = 1, creates = 0;
    bool third_party = false;
};
int main() {
    const std::vector<Scenario> cases {
        {"LAN uses an existing SDK agent", false, true},
        {"LAN creates a missing SDK agent", false, false, true, true, true, false, true, true, 0, 1, 1},
        {"Bambu cloud and LAN share one SDK startup", true, true},
        {"Registered startup failure is not retried through LAN bootstrap", true, true, true, true, true, false, true, true, -71},
        {"Failed provider registration retains LAN fallback", false, false, true, true, true, false, true, true, 0, 1, 1},
        {"Missing SDK library leaves other cloud available", false, false, false, true, true, false, true, true, 0, 0},
        {"Failed SDK creation does not initialize a null agent", false, false, true, false, true, false, true, true, 0, 0, 1},
        {"Disabled networking skips standalone startup", false, false, true, true, false, false, true, true, 0, 0},
        {"Networking update gate skips standalone startup", false, false, true, true, true, true, true, true, 0, 0},
        {"Missing facade retains standalone LAN startup", false, false, true, true, true, false, false, true, 0, 1, 1},
        {"Missing SDK functions do not duplicate registered startup", true, true, true, true, true, false, true, false, 0, 0},
        {"Missing registered SDK handle is not bootstrapped a second time", true, false, true, true, true, false, true, true, 0, 0},
        {"Unrelated cloud provider does not suppress LAN startup", false, false, true, true, true, false, true, true, 0, 1, 1, true}
    };
    unsigned failures = 0;
    for (const auto& c : cases) {
        state = State{};
        state.has_agent = c.existing; state.loaded = c.loaded;
        state.create_succeeds = c.create_succeeds; state.functions = c.functions;
        state.result = c.start_result;
        try {
            GUI_App app;
            app.network.m_cloud_agents.emplace(ORCA_CLOUD_PROVIDER, std::make_shared<ICloudServiceAgent>());
            if (c.registered) app.network.m_cloud_agents.emplace(BBL_CLOUD_PROVIDER, std::make_shared<BBLCloudServiceAgent>());
            if (c.third_party) app.network.m_cloud_agents.emplace("third-party", std::make_shared<ICloudServiceAgent>());
            if (!c.facade) app.m_agent = nullptr;
            app.m_networking_need_update = c.needs_update;
            app.setup(c.should_load);
            check(state.starts == c.starts, "SDK startup count differs from one-owner contract");
            check(state.creates == c.creates, "SDK creation/fallback policy changed");
            check(state.callbacks == (c.facade ? 1 : 0), "network callback setup changed");
            check(state.other_starts == (c.facade ? (c.third_party ? 2 : 1) : 0), "other cloud startup changed");
            if (c.starts) {
                check(state.configs == 1, "SDK config repeated or omitted");
                check(state.logs == 1, "SDK log init repeated or omitted");
                check(state.certs == 1, "SDK certificate setup repeated or omitted");
                check(state.countries == 1, "SDK country setup repeated or omitted");
                check(state.headers == 1, "SDK headers repeated or omitted");
                check(state.disables == 1, "telemetry disable repeated or omitted");
                check(state.removals == 1, "telemetry file cleanup repeated or omitted");
                if (c.facade) {
                    const auto cb = std::find(state.events.begin(), state.events.end(), "callbacks");
                    const auto start = std::find(state.events.begin(), state.events.end(), "start");
                    check(cb < start, "SDK started before callback setup");
                }
                const auto start = std::find(state.events.begin(), state.events.end(), "start");
                const auto disabled = std::find(state.events.begin(), state.events.end(), "disable");
                // Preserve both current policies: standalone disables before start;
                // registered startup disables immediately after the provider starts.
                check(c.registered ? start < disabled : disabled < start, "telemetry call order changed");
            }
            // A second legitimate network initialization pass must not be suppressed
            // by a process-global once flag or poisoned by the previous failed Start.
            if (c.starts && c.facade && state.has_agent) {
                const int n = state.starts;
                app.setup(c.should_load);
                check(state.starts == n + 1, "later initialization pass suppressed or duplicated");
            }
        } catch (const std::exception& error) {
            ++failures;
            std::cerr << c.name << ": " << error.what() << '\n';
        }
    }
    std::cout << cases.size() << " cases, " << checks << " assertions, " << failures << " failures\n";
    return failures ? 42 : 0;
}
'''


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--source-root", type=Path, default=Path(__file__).resolve().parents[1])
    parser.add_argument("--artifacts", type=Path)
    parser.add_argument("--label", default="candidate")
    parser.add_argument("--compiler", default="c++")
    parser.add_argument("--sanitize", action="store_true")
    args = parser.parse_args()
    scratch = tempfile.TemporaryDirectory(prefix="orca-sdk-startup-") if args.artifacts is None else None
    out = args.artifacts or Path(scratch.name)
    out.mkdir(parents=True, exist_ok=True)
    source = args.source_root
    paths = ["src/slic3r/GUI/GUI_App.cpp", "src/slic3r/Utils/NetworkAgent.cpp", "src/slic3r/Utils/BBLCloudServiceAgent.cpp"]
    gui, network, cloud = [(source / p).read_text() for p in paths]
    start = gui.index("    //BBS set config dir\n", gui.index("bool GUI_App::on_init_network("))
    end = gui.index("    if (!should_load_networking_plugin)", start)
    setup = gui[start:end]
    dispatch = function(network, "template<typename Fn>\nint invoke_on_all_cloud_agents(")
    methods = "\n".join(function(network, signature) for signature in [
        "std::shared_ptr<ICloudServiceAgent> NetworkAgent::get_cloud_agent(",
        *["int NetworkAgent::" + name + "(" for name in ("set_config_dir", "init_log", "set_cert_file", "set_country_code", "start", "track_enable", "track_remove_files")],
    ])
    wrappers = "\n".join(function(cloud, "int BBLCloudServiceAgent::" + name + "(") for name in (
        "set_config_dir", "init_log", "set_cert_file", "set_country_code", "start", "set_extra_http_header", "track_enable", "track_remove_files"))
    cpp = out / (args.label + ".cpp")
    executable = out / (args.label + "-tests")
    cpp.write_text(PRELUDE + dispatch + methods + wrappers + function(gui, "void GUI_App::check_track_enable()") +
                   "\nvoid GUI_App::setup(bool should_load_networking_plugin) {\nconst std::string data_directory = \"fixture-config\";\n" + setup + "\n}\n" + CASES)
    command = [args.compiler, "-std=c++17", "-Wall", "-Wextra", "-Werror", str(cpp), "-o", str(executable)]
    if args.sanitize:
        command += ["-fsanitize=address,undefined", "-fno-omit-frame-pointer", "-g"]
    compiled = subprocess.run(command, capture_output=True, text=True, timeout=60)
    (out / (args.label + "-build.log")).write_text(compiled.stdout + compiled.stderr)
    if compiled.returncode:
        print(compiled.stderr[-3000:])
        return compiled.returncode
    environment = dict(os.environ)
    environment.pop("ORCA_BBL_CONNECTION_TRACE", None)
    result = subprocess.run([str(executable)], capture_output=True, text=True, env=environment, timeout=15)
    (out / (args.label + "-run.log")).write_text(result.stdout + result.stderr)
    record = {"source": str(source), "source_sha256": {p: hashlib.sha256((source / p).read_bytes()).hexdigest() for p in paths},
              "compile_exit": 0, "test_exit": result.returncode, "output": result.stdout + result.stderr,
              "actual_GUI_excerpt_dispatch_lookup_telemetry_and_wrappers": True,
              "cloud_objects_and_SDK_functions_are_offline_adapters": True, "real_network_SDK_wx_or_profiles": False,
              "sanitizers": args.sanitize}
    (out / (args.label + "-result.json")).write_text(json.dumps(record, indent=2) + "\n")
    print(result.stdout + result.stderr, end="")
    return result.returncode


if __name__ == "__main__":
    raise SystemExit(main())
