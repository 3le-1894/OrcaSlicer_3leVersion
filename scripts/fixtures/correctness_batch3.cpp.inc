#include <wx/weakref.h>
#include <wx/string.h>
#include <boost/filesystem.hpp>
#include <algorithm>
#include <array>
#include <cmath>
#include <functional>
#include <iostream>
#include <memory>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace Harness {
namespace fs = boost::filesystem;
static unsigned cases = 0, assertions = 0, failures = 0;
static std::string label;
void check(bool ok, const char* property)
{
    ++assertions;
    if (!ok) { ++failures; std::cerr << "FAIL " << label << ": " << property << '\n'; }
}
void begin(const std::string& name) { label = name; ++cases; }
struct wxWindow : wxTrackable {
    static std::set<const wxWindow*> alive;
    wxWindow() { alive.insert(this); }
    ~wxWindow() { alive.erase(this); }
};
std::set<const wxWindow*> wxWindow::alive;
struct Config {
    std::string last, output;
    int writes = 0;
    std::string get_last_dir() const { return last; }
    std::string get_last_output_dir(const std::string&, bool) const { return output; }
    void update_last_output_dir(const std::string& dir) { output = dir; ++writes; }
};
struct App {
    std::vector<std::function<void()>> queue;
    Config config;
    Config* app_config = &config;
    template<class F> void CallAfter(F f) { queue.emplace_back(std::move(f)); }
    void drain() { auto pending = std::move(queue); queue.clear(); for (auto& fn : pending) fn(); }
};
static App app;
App& wxGetApp() { return app; }
struct ErrorDialog {
    static unsigned shown, stale;
    static wxString last_message;
    static bool last_code;
    ErrorDialog(wxWindow* parent, const wxString& message, bool code) {
        if (parent && !wxWindow::alive.count(parent)) ++stale;
        last_message = message; last_code = code;
    }
    void ShowModal() { ++shown; }
};
unsigned ErrorDialog::shown = 0, ErrorDialog::stale = 0;
wxString ErrorDialog::last_message;
bool ErrorDialog::last_code = false;
// ACTUAL_SHOW_ERROR

void lifetime_tests()
{
    begin("live parent keeps its error");
    { wxWindow parent; const auto count = ErrorDialog::shown; show_error(&parent, "live", true);
      check(ErrorDialog::shown == count, "deferred until queue drain"); app.drain();
      check(ErrorDialog::shown == count + 1, "one dialog"); check(ErrorDialog::last_code, "code flag retained"); }
    begin("destroyed parent suppresses its error");
    { auto parent = std::make_unique<wxWindow>(); const auto count = ErrorDialog::shown;
      const auto stale = ErrorDialog::stale; show_error(parent.get(), "gone", false); parent.reset(); app.drain();
      check(ErrorDialog::shown == count, "no stale-parent dialog"); check(ErrorDialog::stale == stale, "no stale pointer used"); }
    begin("intentional null parent still reports");
    { const auto count = ErrorDialog::shown; show_error(nullptr, "unparented", false); app.drain();
      check(ErrorDialog::shown == count + 1, "null-parent dialog retained"); check(!ErrorDialog::last_code, "false code flag retained"); }
    begin("message is copied into deferred event");
    { wxWindow parent; wxString message = "original"; show_error(&parent, message, false); message = "changed";
      app.drain(); check(ErrorDialog::last_message == "original", "original text copied"); }
    begin("independent parents do not suppress each other");
    { auto gone = std::make_unique<wxWindow>(); wxWindow live; const auto count = ErrorDialog::shown;
      show_error(gone.get(), "gone", false); show_error(&live, "survives", true); gone.reset(); app.drain();
      check(ErrorDialog::shown == count + 1, "one surviving dialog"); check(ErrorDialog::last_message == "survives", "correct surviving message"); }
    begin("reused storage does not revive a destroyed parent");
    { alignas(wxWindow) unsigned char storage[sizeof(wxWindow)]; auto* old = new(storage) wxWindow;
      const auto count = ErrorDialog::shown; show_error(old, "old generation", false); old->~wxWindow();
      auto* replacement = new(storage) wxWindow; app.drain(); check(ErrorDialog::shown == count, "old weak reference stays expired"); replacement->~wxWindow(); }
    begin("draining the queue twice does not repeat dialogs");
    { wxWindow parent; const auto count = ErrorDialog::shown; show_error(&parent, "once", false);
      app.drain(); app.drain(); check(ErrorDialog::shown == count + 1, "once-only deferred event"); }
}

static wxString home;
wxString wxGetHomeDir() { return home; }
wxString from_u8(const std::string& value) { return wxString::FromUTF8(value); }
wxString from_path(const fs::path& value) { return from_u8(value.string()); }
fs::path into_path(const wxString& value) { return fs::path(value.utf8_string()); }
bool is_shapes_dir(const std::string& value) { return value.find("/shapes") != std::string::npos; }
constexpr int wxFD_SAVE = 1, wxFD_OVERWRITE_PROMPT = 2, wxPD_APP_MODAL = 4;
static wxString captured_dir, captured_filename, selected_path;
static int captured_flags = 0, result_code = wxID_CANCEL;
struct wxFileDialog {
    wxFileDialog(wxWindow*, const wxString&, const wxString& dir, const wxString& filename, const wxString&, int flags) {
        captured_dir = dir; captured_filename = filename; captured_flags = flags;
    }
    int ShowModal() const { return result_code; }
    wxString GetPath() const { return selected_path; }
};
// ACTUAL_CHOOSER

void directory_tests(const fs::path& root)
{
    fs::create_directories(root);
    for (const char* n : {"home", "project", "export", "last", "shapes", "unicode space Ω"}) fs::create_directories(root/n);
    home = from_path(root/"home");
    struct Row { const char* name; const char* parent; const char* output; const char* last; const char* expected; };
    const std::vector<Row> rows = {
        {"existing project first", "project", "export", "last", "project"},
        {"new project uses last output", "", "export", "last", "export"},
        {"missing project uses output", "missing", "export", "last", "export"},
        {"shapes use last opened first", "shapes", "export", "last", "last"},
        {"missing shapes last falls to output", "shapes", "export", "missing", "export"},
        {"missing output falls to last", "", "missing", "last", "last"},
        {"empty output falls to last", "", "", "last", "last"},
        {"all empty falls to home", "", "", "", "home"},
        {"all missing falls to home", "missing", "missing2", "missing3", "home"},
        {"unicode and spaces preserved", "unicode space Ω", "export", "last", "unicode space Ω"},
    };
    auto path = [&](const char* value) { return *value ? (root/value).string() : std::string(); };
    for (const auto& row : rows) {
        begin(row.name); app.config = Config{path(row.last), path(row.output), 0}; result_code = wxID_CANCEL;
        auto output = *row.parent ? root/row.parent/"part.3mf" : fs::path("part.3mf");
        const auto result = choose_file(output);
        check(captured_dir == from_path(root/row.expected), "folder preference and fallback");
        check(captured_filename == "part.3mf", "filename retained");
        check(captured_flags == (wxFD_SAVE | wxFD_OVERWRITE_PROMPT | wxPD_APP_MODAL), "save/overwrite/modal flags retained");
        check(result == "<cancel>", "cancel sentinel retained"); check(app.config.writes == 0, "cancel does not update saved folder");
    }
    begin("accepted selection records only selected folder");
    app.config = Config{(root/"last").string(), (root/"export").string(), 0};
    result_code = wxID_OK; selected_path = from_path(root/"project"/"chosen.3mf");
    check(choose_file("part.3mf") == selected_path, "selected path returned");
    check(app.config.writes == 1, "one folder update"); check(app.config.output == (root/"project").string(), "selected folder recorded");
    check(!fs::exists(root/"project"/"chosen.3mf"), "chooser does not write a project file");
    begin("unexpected dialog status has no side effect");
    result_code = -777; app.config.writes = 0;
    check(choose_file("part.stl").empty(), "unexpected result returns empty string");
    check(captured_filename == "part.stl", "shared export filename preserved"); check(app.config.writes == 0, "unexpected result does not update config");
    fs::remove_all(root);
}

struct Position { double height; double z() const { return height; } };
struct Hops { std::array<double, 2> values{0.4,1.2}; double get_at(unsigned i) const { return values.at(i); } };
struct Writer {
    struct { Hops z_hop; } config;
    Position position{0};
    double requested = -1;
    bool forced = false;
    Position get_position() const { return position; }
    std::string travel_to_z(double z, const std::string& = {}, bool force = false) {
        requested = z; forced = force;
        if (!force && std::abs(z - position.height) < 1e-9) return {};
        position.height = z; return "G1 Z" + std::to_string(z) + "\n";
    }
};
struct File { std::string output; void write(const std::string& s) { output += s; } };
struct Transition {
    Writer m_writer;
    File file;
    double m_max_layer_z = 20;
    std::array<unsigned,2> indices{1,0};
    unsigned get_filament_config_index(int slot) const { return indices.at(slot); }
    void run(bool prime_extruder, unsigned initial_extruder_id) {
        (void)prime_extruder;
// ACTUAL_TRAVEL
    }
};
void transition_tests()
{
    for (bool change : {false,true}) for (unsigned filament : {0u,1u}) for (double current : {20.,20.4,23.}) {
        begin(std::string(change ? "filament-change" : "same-filament") + " slot " + std::to_string(filament) + " Z " + std::to_string(current));
        Transition t; t.m_writer.position.height=current; const double minimum=20+t.m_writer.config.z_hop.get_at(t.get_filament_config_index(filament));
        Writer baseline=t.m_writer; const auto baseline_line=baseline.travel_to_z(minimum);
        t.run(change,filament);
        if (change) {
            check(t.m_writer.requested + 1e-9 >= minimum, "never below object plus hop");
            check(t.m_writer.requested + 1e-9 >= current, "never below parsed tool-change height");
            check(t.m_writer.forced, "explicit Z after filament change"); check(!t.file.output.empty(), "Z emitted even when writer thinks already there");
        } else {
            check(t.file.output==baseline_line, "same-filament output byte-identical to old transition");
            check(!t.m_writer.forced, "ordinary Z suppression preserved");
        }
    }
}
} // namespace Harness

int main(int argc, char** argv)
{
    if (argc != 2) return 2;
    Harness::lifetime_tests(); Harness::directory_tests(argv[1]); Harness::transition_tests();
    std::cout << Harness::cases << " cases, " << Harness::assertions << " assertions, " << Harness::failures << " failures\n";
    return Harness::failures ? 1 : 0;
}
