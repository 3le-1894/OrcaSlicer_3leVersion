#include <catch2/catch_all.hpp>

#include "libslic3r/GCode/GCodeProcessor.hpp"
#include "libslic3r/GCodeReader.hpp"
#include "libslic3r/MultiNozzleUtils.hpp"

#include "test_helpers.hpp"
#include "test_utils.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <limits>
#include <optional>
#include <set>
#include <sstream>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

using namespace Slic3r;
using namespace Slic3r::Test;

// An adaptive pressure advance model predicting the same pressure advance at every flow and acceleration.
static std::string constant_pressure_advance_model(const std::string &pa)
{
    return pa + ",1,1000\n" + pa + ",500,1000\n" + pa + ",1,100000\n" + pa + ",500,100000";
}

// The pressure advance values a Klipper G-code sets.
static std::set<std::string> pressure_advance_values(const std::string &gcode)
{
    const std::string token = "SET_PRESSURE_ADVANCE ADVANCE=";
    std::set<std::string> values;
    std::istringstream stream(gcode);
    for (std::string line; std::getline(stream, line);)
        if (line.rfind(token, 0) == 0)
            values.insert(line.substr(token.size(), line.find(';') - token.size()));
    return values;
}

// Pressure advance, and the adaptive pressure advance model, are tuned per extruder variant like the
// other filament variant settings.
TEST_CASE("Each filament sets the pressure advance of its extruder variant", "[MultiFilament]")
{
    auto [nozzle_volume_type, filament, pressure_advance, adaptive_pressure_advance] = GENERATE(table<NozzleVolumeType, int, std::string, std::string>({
        { nvtStandard, 1, "0.021", "0.012" },
        { nvtHighFlow, 1, "0.037", "0.034" },
        { nvtHighFlow, 2, "0.043", "0.056" }, // filament 2 defines no High Flow variant
    }));
    const bool adaptive = GENERATE(false, true);
    DYNAMIC_SECTION(get_nozzle_volume_type_string(nozzle_volume_type) << " nozzle, filament " << filament << (adaptive ? ", adaptive" : "")) {
        DynamicPrintConfig config = multifilament_config(2, {
            { "gcode_flavor",               "klipper" },
            { "extruder_variant_list",      "Direct Drive Standard,Direct Drive High Flow" },
            // filament 1 defines Standard (0.021) and High Flow (0.037), filament 2 Standard (0.043)
            { "filament_extruder_variant",  "Direct Drive Standard;Direct Drive High Flow;Direct Drive Standard" },
            { "filament_self_index",        "1,1,2" },
            { "enable_pressure_advance",    "1,1,1" },
            { "pressure_advance",           "0.021,0.037,0.043" },
            { "adaptive_pressure_advance",  adaptive ? "1,1,1" : "0,0,0" },
            { "sparse_infill_filament_id",  filament },
            { "internal_solid_filament_id", filament },
            { "top_surface_filament_id",    filament },
            { "bottom_surface_filament_id", filament },
            { "outer_wall_filament_id",     filament },
            { "inner_wall_filament_id",     filament },
            { "enable_prime_tower",         0 },
            { "skirt_loops",                0 },
            { "brim_type",                  "no_brim" },
            // custom G-code indexes the per-filament arrays by filament
            { "machine_start_gcode",        "; start pressure advance {pressure_advance[initial_extruder]}" },
        });
        config.option<ConfigOptionStrings>("adaptive_pressure_advance_model")->values = {
            constant_pressure_advance_model("0.012"), constant_pressure_advance_model("0.034"), constant_pressure_advance_model("0.056") };
        config.option<ConfigOptionEnumsGeneric>("nozzle_volume_type", true)->values = { nozzle_volume_type };
        const std::string gcode = slice({ cube(20) }, config);

        // The toolchange sets the variant's pressure advance; with adaptive pressure advance, the
        // prediction of the variant's model then replaces it.
        std::set<std::string> expected{ pressure_advance };
        if (adaptive)
            expected.insert(adaptive_pressure_advance);
        CHECK(pressure_advance_values(gcode) == expected);
        CHECK(gcode.find("; start pressure advance " + pressure_advance + "\n") != std::string::npos);
    }
}

// On a printer with two extruders, a filament takes the pressure advance of the variant of the extruder
// it is mapped to, whichever filament and extruder that is.
TEST_CASE("Each filament sets the pressure advance of its extruder variant on a two-extruder printer", "[MultiFilament]")
{
    auto [filament, extruder, pressure_advance, adaptive_pressure_advance] = GENERATE(table<int, int, std::string, std::string>({
        { 1, 1, "0.021", "0.012" },
        { 1, 2, "0.037", "0.034" },
        { 2, 1, "0.043", "0.056" },
        { 2, 2, "0.049", "0.078" },
    }));
    const bool adaptive = GENERATE(false, true);
    DYNAMIC_SECTION("filament " << filament << " on extruder " << extruder << (adaptive ? ", adaptive" : "")) {
        // the other filament goes on the other extruder
        const std::string filament_map = filament == 1 ? std::to_string(extruder) + "," + std::to_string(3 - extruder) :
                                                         std::to_string(3 - extruder) + "," + std::to_string(extruder);
        DynamicPrintConfig config = multifilament_config(2, {
            { "gcode_flavor",                   "klipper" },
            { "single_extruder_multi_material", 0 },
            { "nozzle_diameter",                "0.4,0.4" },
            { "extruder_printable_height",      "0,0" },
            // extruder 1 has a Standard nozzle, extruder 2 a High Flow one
            { "printer_extruder_id",            "1,2" },
            { "printer_extruder_variant",       "Direct Drive Standard;Direct Drive High Flow" },
            { "extruder_variant_list",          "Direct Drive Standard;Direct Drive High Flow" },
            { "filament_map",                   filament_map },
            // both filaments define Standard and High Flow
            { "filament_extruder_variant",      "Direct Drive Standard;Direct Drive High Flow;Direct Drive Standard;Direct Drive High Flow" },
            { "filament_self_index",            "1,1,2,2" },
            { "enable_pressure_advance",        "1,1,1,1" },
            { "pressure_advance",               "0.021,0.037,0.043,0.049" },
            { "adaptive_pressure_advance",      adaptive ? "1,1,1,1" : "0,0,0,0" },
            { "sparse_infill_filament_id",      filament },
            { "internal_solid_filament_id",     filament },
            { "top_surface_filament_id",        filament },
            { "bottom_surface_filament_id",     filament },
            { "outer_wall_filament_id",         filament },
            { "inner_wall_filament_id",         filament },
            { "enable_prime_tower",             0 },
            { "skirt_loops",                    0 },
            { "brim_type",                      "no_brim" },
            // custom G-code indexes the per-filament arrays by filament
            { "machine_start_gcode",            "; start pressure advance {pressure_advance[initial_extruder]}" },
        });
        config.option<ConfigOptionStrings>("adaptive_pressure_advance_model")->values = {
            constant_pressure_advance_model("0.012"), constant_pressure_advance_model("0.034"),
            constant_pressure_advance_model("0.056"), constant_pressure_advance_model("0.078") };
        config.option<ConfigOptionEnumsGeneric>("extruder_type", true)->values = { etDirectDrive, etDirectDrive };
        config.option<ConfigOptionEnumsGeneric>("nozzle_volume_type", true)->values = { nvtStandard, nvtHighFlow };
        // keep the mapping above rather than grouping the filaments automatically
        config.option<ConfigOptionEnum<FilamentMapMode>>("filament_map_mode", true)->value = fmmManual;
        const std::string gcode = slice({ cube(20) }, config);

        std::set<std::string> expected{ pressure_advance };
        if (adaptive)
            expected.insert(adaptive_pressure_advance);
        CHECK(pressure_advance_values(gcode) == expected);
        CHECK(gcode.find("; start pressure advance " + pressure_advance + "\n") != std::string::npos);
    }
}

// 0-based tool indices used by extrusions whose role comment contains `role` (needs gcode_comments).
static std::set<int> tools_for_role(const std::string& gcode, const std::string& role)
{
    std::set<int> tools;
    int current_tool = 0;
    GCodeReader reader;
    reader.parse_buffer(gcode, [&](GCodeReader& self, const GCodeReader::GCodeLine& line) {
        const std::string cmd(line.cmd());
        if (cmd.size() >= 2 && cmd[0] == 'T' && std::isdigit((unsigned char)cmd[1]))
            current_tool = std::stoi(cmd.substr(1));
        else if (line.extruding(self) && std::string(line.comment()).find(role) != std::string::npos)
            tools.insert(current_tool);
    });
    return tools;
}

// X where the nozzle sits while each tagged _WAIT_FOR_TEMP_ON_WIPE_TOWER M109 blocks:
// the nearest preceding G1 carrying an X (the park travel emitted just before the wait).
static std::vector<double> wait_park_xs(const std::string& gcode)
{
    std::vector<std::string> lines;
    std::istringstream stream(gcode);
    for (std::string line; std::getline(stream, line);)
        lines.emplace_back(std::move(line));
    std::vector<double> xs;
    for (size_t i = 0; i < lines.size(); ++i) {
        if (lines[i].rfind("M109", 0) != 0 || lines[i].find("_WAIT_FOR_TEMP_ON_WIPE_TOWER") == std::string::npos)
            continue;
        for (size_t j = i; j-- > 0;) {
            if (lines[j].rfind("G1 ", 0) != 0)
                continue;
            const size_t x_pos = lines[j].find('X');
            if (x_pos == std::string::npos)
                continue;
            xs.push_back(std::stod(lines[j].substr(x_pos + 1)));
            break;
        }
    }
    return xs;
}

// Estimated print time at each 1-based line of an exported G-code file, from a second
// GCodeProcessor pass over it. MoveVertex::time is the duration of one move and gcode_id is the
// line it came from (already rebased past the M73 insertions), so the running sum before the first
// move of a line is the elapsed time at that line. The file carries its own config footer, so
// process_file configures the processor -- including the shared s_IsBBLPrinter static that other
// tests in this binary mutate -- from the settings the export itself used.
static std::vector<double> elapsed_time_by_line(const std::string& gcode)
{
    ScopedTemporaryFile temp_gcode(".gcode");
    {
        std::ofstream os(temp_gcode.string());
        os << gcode;
    }
    GCodeProcessor processor;
    processor.process_file(temp_gcode.string());

    constexpr size_t    NORMAL  = size_t(PrintEstimatedStatistics::ETimeMode::Normal);
    const size_t        n_lines = size_t(std::count(gcode.begin(), gcode.end(), '\n')) + 2;
    std::vector<double> elapsed(n_lines, 0.);
    double              running = 0.;
    size_t              next    = 0;
    for (const auto& move : processor.get_result().moves) {
        const size_t id = std::min<size_t>(move.gcode_id, n_lines - 1);
        while (next <= id)
            elapsed[next++] = running;
        running += move.time[NORMAL];
    }
    while (next < n_lines)
        elapsed[next++] = running;
    return elapsed;
}

// The temperature-relevant projection of `gcode`: every M104/M109/Tn line, plus the toolchange and
// priming markers that anchor them, in order. A preheat -- an M104 the GCodeProcessor backtrace
// inserts mid-object, outside any block, naming a tool other than the one currently loaded -- also
// carries "lead <n>s", the estimated time from there to the tool change it heats for, which is the
// property preheat_time controls. No other temperature command gets one: for an M104 retargeting
// the active tool (the first-layer-to-other-layers bump) or one inside a block, the distance to the
// next Tn is a layer time or a handful of moves and says nothing about preheat_time. Everything
// else is dropped, so the trace does not move when travel, tower geometry or line numbering do.
static std::vector<std::string> temperature_trace(const std::string& gcode)
{
    std::vector<std::string> lines;
    std::istringstream       stream(gcode);
    for (std::string line; std::getline(stream, line);) {
        line.erase(0, line.find_first_not_of(" \t"));
        while (!line.empty() && (line.back() == '\r' || line.back() == ' ' || line.back() == '\t'))
            line.pop_back();
        lines.emplace_back(std::move(line));
    }
    const std::vector<double> elapsed = elapsed_time_by_line(gcode);

    const auto is_tool = [](const std::string& l) { return l.size() >= 2 && l[0] == 'T' && std::isdigit((unsigned char) l[1]); };
    const auto is_temp = [](const std::string& l) { return l.rfind("M104", 0) == 0 || l.rfind("M109", 0) == 0; };
    const auto marker  = [](const std::string& l) -> const char* {
        for (const char* m : { "; CP TOOLCHANGE START", "; CP TOOLCHANGE END", "; CP PRIMING START", "; CP PRIMING END" })
            if (l.find(m) != std::string::npos)
                return m;
        return nullptr;
    };

    // Tool a "T<n>" line, or the "T<n>" argument of an M104, names -- or -1 when it names none.
    const auto tool_of = [&is_tool](const std::string& l) -> int {
        size_t t = std::string::npos; // index of the 'T'
        if (is_tool(l))
            t = 0;
        else if (l.rfind("M104", 0) == 0 && l.find(" T") != std::string::npos)
            t = l.find(" T") + 1;
        if (t == std::string::npos || t + 1 >= l.size() || !std::isdigit((unsigned char) l[t + 1]))
            return -1;
        return std::stoi(l.substr(t + 1));
    };

    std::vector<std::string> trace;
    bool                     in_block     = false;
    int                      current_tool = -1;
    for (size_t i = 0; i < lines.size(); ++i) {
        if (const char* m = marker(lines[i])) {
            in_block = std::string(m).find("START") != std::string::npos;
            trace.emplace_back(m); // the marker alone: some carry a trailing tool id, some do not
        } else if (is_tool(lines[i]) || is_temp(lines[i])) {
            std::string entry = lines[i];
            const int   named = tool_of(lines[i]);
            if (!in_block && lines[i].rfind("M104", 0) == 0 && current_tool != -1 && named != -1 && named != current_tool) {
                size_t tn = i;
                while (tn < lines.size() && !is_tool(lines[tn]))
                    ++tn;
                if (tn < lines.size()) {
                    char lead[32];
                    std::snprintf(lead, sizeof(lead), "\tlead %.1fs", elapsed[tn + 1] - elapsed[i + 1]);
                    entry += lead;
                }
            }
            if (is_tool(lines[i]))
                current_tool = named;
            trace.emplace_back(std::move(entry));
        }
    }
    return trace;
}

// "M104 S240 T0 ; preheat T0 time: 31s<TAB>lead 30.9s" carries the same quantity twice, and both
// vary by toolchain: the backtrace picks the first line at least preheat_time out, so a sub-tenth
// difference in the estimate selects a neighbouring move and "lead" steps by that move's duration.
// Tolerate "lead", still far below the tens of seconds a displaced preheat would shift it. Check
// "time:" against its own entry's "lead" instead of across runs -- being a rounding of it, that
// still catches a change in how it is derived without tracking the absolute estimate.
static constexpr double TRACE_TIME_TOLERANCE_S = 1.5;
static constexpr double TRACE_ROUNDING_SLACK_S = 0.05; // correct rounding keeps |time - lead| <= 0.5

struct TraceEntry
{
    std::string           text;   // timing values replaced by a placeholder
    std::optional<double> time_s;
    std::optional<double> lead_s;
};

static TraceEntry parse_trace_entry(const std::string& entry)
{
    TraceEntry out;
    std::string text = entry;

    // Split off the tail only when it really is a "lead <n>s", so an unexpected one still compares.
    const size_t tab = text.find('\t');
    if (tab != std::string::npos) {
        const std::string tail = text.substr(tab + 1); // "lead 30.2s"
        const size_t      sp   = tail.find(' ');
        if (sp != std::string::npos && sp + 1 < tail.size()
            && std::isdigit(static_cast<unsigned char>(tail[sp + 1]))) {
            out.lead_s = std::stod(tail.substr(sp + 1));
            text.erase(tab);
        }
    }

    static constexpr std::string_view k_time = "time: ";
    const size_t                      at     = text.find(k_time);
    // Require a digit first: a dots-only run would otherwise reach std::stod and throw.
    if (at != std::string::npos && at + k_time.size() < text.size()
        && std::isdigit(static_cast<unsigned char>(text[at + k_time.size()]))) {
        const size_t first = at + k_time.size();
        size_t       last  = first;
        while (last < text.size() && (std::isdigit(static_cast<unsigned char>(text[last])) || text[last] == '.'))
            ++last;
        out.time_s = std::stod(text.substr(first, last - first));
        text.replace(first, last - first, "<n>"); // surrounding text, incl. the "s", still compared
    }

    out.text = std::move(text);
    return out;
}

static bool timings_match(const std::optional<double>& a, const std::optional<double>& b)
{
    if (a.has_value() != b.has_value())
        return false;
    return !a.has_value() || std::abs(*a - *b) <= TRACE_TIME_TOLERANCE_S;
}

// "time:" must be its own entry's "lead" rounded to a whole second.
static bool time_is_rounded_lead(const TraceEntry& e)
{
    if (!e.time_s.has_value() || !e.lead_s.has_value())
        return true; // nothing to cross-check
    return std::abs(*e.time_s - *e.lead_s) <= 0.5 + TRACE_ROUNDING_SLACK_S;
}

// `a` is the slice under test, `b` the recorded golden.
static bool trace_entries_match(const std::string& a, const std::string& b)
{
    const auto x = parse_trace_entry(a);
    const auto y = parse_trace_entry(b);
    if (x.text != y.text)
        return false;
    // A field appearing or disappearing is a real change even though the values are tolerated.
    if (x.time_s.has_value() != y.time_s.has_value())
        return false;
    return timings_match(x.lead_s, y.lead_s) && time_is_rounded_lead(x);
}

// Tool index = filament id - 1; brim and skirt follow the wall filament.
TEST_CASE("Each feature prints with its assigned filament", "[MultiFilament]")
{
    auto [infill_filament, wall_filament] = GENERATE(table<int, int>({ {1, 1}, {1, 2}, {2, 1}, {2, 2} }));
    DYNAMIC_SECTION("infill filament " << infill_filament << ", wall filament " << wall_filament) {
        const std::string gcode = slice({ cube(20) },
            multifilament_config(2, {
                { "sparse_infill_filament_id",  infill_filament },
                { "internal_solid_filament_id", infill_filament },
                { "top_surface_filament_id",    infill_filament },
                { "bottom_surface_filament_id", infill_filament },
                { "outer_wall_filament_id",     wall_filament },
                { "inner_wall_filament_id",     wall_filament },
                { "skirt_loops",                1 },
                { "brim_type",                  "outer_only" },
                { "brim_width",                 5 },
            }));
        const std::set<int> wall_tool{ wall_filament - 1 };
        const std::set<int> infill_tool{ infill_filament - 1 };
        CHECK(tools_for_role(gcode, "perimeter") == wall_tool);
        CHECK(tools_for_role(gcode, "infill")    == infill_tool); // sparse + solid + top/bottom
        CHECK(tools_for_role(gcode, "brim")      == wall_tool);
        CHECK(tools_for_role(gcode, "skirt")     == wall_tool);
    }
}

TEST_CASE("Each feature prints with its assigned filament (three filaments)", "[MultiFilament]")
{
    const std::string gcode = slice({ cube(20) },
        multifilament_config(3, {
            { "sparse_infill_filament_id",  2 },
            { "internal_solid_filament_id", 2 },
            { "top_surface_filament_id",    2 },
            { "bottom_surface_filament_id", 2 },
            { "outer_wall_filament_id",     3 },
            { "inner_wall_filament_id",     3 },
            { "skirt_loops",                0 },
            { "brim_type",                  "no_brim" },
        }));
    CHECK(tools_for_role(gcode, "perimeter") == std::set<int>{ 2 }); // filament 3
    CHECK(tools_for_role(gcode, "infill")    == std::set<int>{ 1 }); // filament 2
}

// The override must survive tool ordering: object 1's walls print on their filament's
// tool, object 0 stays on the first. If dropped, every wall prints on tool 0.
TEST_CASE("Per-object wall filament override is honored", "[MultiFilament]")
{
    const std::string gcode = slice_with_object_overrides(
        { cube(20), cube(20) },
        multifilament_config(2, {
            { "skirt_loops",    0 },
            { "brim_type",      "no_brim" },
            { "print_sequence", "by object" },
        }),
        { {}, { { "outer_wall_filament_id", 2 }, { "inner_wall_filament_id", 2 } } });
    CHECK(tools_for_role(gcode, "perimeter") == std::set<int>{ 0, 1 });
    CHECK(tools_for_role(gcode, "infill")    == std::set<int>{ 0 }); // infill not overridden: stays on F1
}

// With wait_for_temp_on_wipe_tower the blocking M109 moves from right after the Tn command to
// a stop point parked beside the wipe tower (heat-up drool falls next to the tower, not onto
// its top): tagged with _WAIT_FOR_TEMP_ON_WIPE_TOWER, after the toolchange and before the
// repositioning move and the first extrusion of the purge. The restore that used to block there
// demotes to a non-blocking M104 and moves ahead of the Tn, so the incoming tool heats up over
// the change itself. Ordering and the off-tower stop are the contract here.
TEST_CASE("Toolchange temperature wait moves to the wipe tower when enabled", "[MultiFilament]")
{
    const bool wait_on_tower = GENERATE(false, true);
    DYNAMIC_SECTION("wait_for_temp_on_wipe_tower " << (wait_on_tower ? 1 : 0)) {
        const std::string gcode = slice_with_object_overrides(
            { cube(20), cube(20) },
            multifilament_config(2, {
                // These temperature-order fixtures require one filament on each physical tool.
            { "filament_map", "1,2" }, { "filament_map_mode", "Manual" },
            { "nozzle_diameter",                "0.4,0.4" },
                { "printer_extruder_id",            "1,2" },
                { "printer_extruder_variant",       "Direct Drive Standard;Direct Drive Standard" },
                { "extruder_printable_height",      "0,0" },
                { "single_extruder_multi_material", 0 },
                { "enable_prime_tower",             1 },
                { "prime_tower_width",              35 },
                { "wipe_tower_x",                   "50" },
                { "wipe_tower_y",                   "50" },
                { "ooze_prevention",                1 },
                { "standby_temperature_delta",      -40 },
                // The post-processor's own preheat pass also inserts an M104 for the incoming
                // filament ahead of the Tn; switch it off so the temperature commands under test
                // are the only ones in the toolchange block.
                { "preheat_time",                   0 },
                { "wait_for_temp_on_wipe_tower",    wait_on_tower ? 1 : 0 },
            }),
            // One filament per object -> a toolchange on every layer. Assigned at the object
            // level: the used-filament count that gates the prime tower is derived from
            // object/volume configs on the harness's single apply (region filament ids such
            // as sparse_infill_filament_id are not counted there and the tower would be
            // silently disabled).
            { { { "extruder", 1 } }, { { "extruder", 2 } } });

        // Split into lines and scan the "; CP TOOLCHANGE START".."; CP TOOLCHANGE END" blocks.
        std::vector<std::string> lines;
        std::istringstream gcode_stream(gcode);
        for (std::string line; std::getline(gcode_stream, line);)
            lines.emplace_back(std::move(line));
        const auto is_tool_line   = [](const std::string& l) { return l.size() >= 2 && l[0] == 'T' && std::isdigit((unsigned char)l[1]); };
        const auto is_m109_line   = [](const std::string& l) { return l.rfind("M109", 0) == 0; };
        // A non-blocking set-temperature naming one specific tool, e.g. "M104 S255 T1".
        const auto is_m104_for_tool = [](const std::string& l, int tool) {
            if (l.rfind("M104", 0) != 0)
                return false;
            const std::string token = " T" + std::to_string(tool);
            const size_t      at    = l.find(token);
            return at != std::string::npos && !std::isdigit((unsigned char)l[at + token.size()]);
        };
        const auto is_tagged_wait = [](const std::string& l) { return l.find("_WAIT_FOR_TEMP_ON_WIPE_TOWER") != std::string::npos; };
        const auto is_extruding   = [](const std::string& l) {
            if (l.rfind("G1 ", 0) != 0)
                return false;
            const size_t e = l.find(" E");
            return e != std::string::npos && l.find_first_of("XY") != std::string::npos && l[e + 2] != '-';
        };

        int checked_blocks = 0;
        for (size_t i = 0; i < lines.size(); ++i) {
            if (lines[i].find("; CP TOOLCHANGE START") == std::string::npos)
                continue;
            size_t block_end = i;
            while (block_end < lines.size() && lines[block_end].find("; CP TOOLCHANGE END") == std::string::npos)
                ++block_end;
            size_t tool_line = block_end;
            for (size_t j = i; j < block_end; ++j)
                if (is_tool_line(lines[j])) { tool_line = j; break; }
            if (tool_line == block_end)
                continue; // final unload block, no toolchange
            ++checked_blocks;

            // Where the incoming tool's target temperature is raised, relative to its Tn.
            const int new_tool = std::stoi(lines[tool_line].substr(1));
            size_t    preheat = tool_line, restore = block_end;
            for (size_t j = i; j < tool_line; ++j)
                if (is_m104_for_tool(lines[j], new_tool)) { preheat = j; break; }
            for (size_t j = tool_line + 1; j < block_end; ++j)
                if (is_m104_for_tool(lines[j], new_tool)) { restore = j; break; }

            size_t tagged_wait = block_end, untagged_m109 = block_end, first_extrusion = block_end;
            for (size_t j = tool_line + 1; j < block_end; ++j) {
                if (is_m109_line(lines[j]) && tagged_wait == block_end && is_tagged_wait(lines[j]))
                    tagged_wait = j;
                if (is_m109_line(lines[j]) && untagged_m109 == block_end && !is_tagged_wait(lines[j]))
                    untagged_m109 = j;
                if (first_extrusion == block_end && is_extruding(lines[j]))
                    first_extrusion = j;
            }
            INFO("toolchange block at line " << i + 1);
            if (wait_on_tower) {
                // The only blocking wait is the tagged one, parked beside the tower before the purge.
                REQUIRE(tagged_wait < block_end);
                CHECK(untagged_m109 == block_end);
                // The target is raised ahead of the toolchange, so the incoming tool heats up
                // while it is picked up, and nothing sets it again afterwards.
                CHECK(preheat < tool_line);
                CHECK(restore == block_end);
                REQUIRE(first_extrusion < block_end);
                CHECK(tagged_wait < first_extrusion);
                // The travel preceding the wait parks outside the tower footprint. The tower
                // auto-sizes, so derive its extent from the purge extrusions of this block.
                size_t stop_line = block_end;
                for (size_t j = tagged_wait; j-- > tool_line;)
                    if (lines[j].rfind("G1 ", 0) == 0 && lines[j].find('X') != std::string::npos) { stop_line = j; break; }
                REQUIRE(stop_line < block_end);
                const double stop_x = std::stod(lines[stop_line].substr(lines[stop_line].find('X') + 1));
                double purge_min_x = std::numeric_limits<double>::max(), purge_max_x = std::numeric_limits<double>::lowest();
                for (size_t j = tagged_wait; j < block_end; ++j) {
                    const size_t x_pos = lines[j].find('X');
                    if (!is_extruding(lines[j]) || x_pos == std::string::npos)
                        continue;
                    const double x = std::stod(lines[j].substr(x_pos + 1));
                    purge_min_x = std::min(purge_min_x, x);
                    purge_max_x = std::max(purge_max_x, x);
                }
                REQUIRE(purge_min_x <= purge_max_x);
                INFO("stop travel: " << lines[stop_line] << " purge x range: " << purge_min_x << ".." << purge_max_x);
                const bool beside_tower = stop_x < purge_min_x - 0.5 || stop_x > purge_max_x + 0.5;
                CHECK(beside_tower);
            } else {
                // Stock behavior: the blocking wait follows the toolchange command directly, and
                // nothing raises the incoming tool's target before it.
                REQUIRE(untagged_m109 < block_end);
                CHECK(tagged_wait == block_end);
                CHECK(preheat == tool_line);
                if (first_extrusion < block_end)
                    CHECK(untagged_m109 < first_extrusion);
            }
            i = block_end;
        }
        REQUIRE(checked_blocks > 0);
        if (!wait_on_tower)
            CHECK(gcode.find("_WAIT_FOR_TEMP_ON_WIPE_TOWER") == std::string::npos);
    }
}

// Priming runs before the first layer is set up, so set_extruder sees no layer at all: its
// on_first_layer() test is false and print_z is the initial layer height rather than 0. The
// tower nonetheless blocks on the first layer temperature there, so the pre-heat raised ahead
// of each priming Tn has to name that same temperature — pre-heating to the "other layers"
// value instead leaves the tagged M109 asking the firmware to cool back down before the
// priming lines are extruded.
TEST_CASE("Wipe tower priming pre-heats to the first layer temperature", "[MultiFilament]")
{
    const std::string gcode = slice_with_object_overrides(
        { cube(20), cube(20) },
        multifilament_config(2, {
            { "nozzle_diameter",                        "0.4,0.4" },
            { "printer_extruder_id",                    "1,2" },
            { "printer_extruder_variant",               "Direct Drive Standard,Direct Drive Standard" },
            { "extruder_printable_height",              "0,0" },
            { "single_extruder_multi_material",         0 },
            { "single_extruder_multi_material_priming", 1 },
            { "enable_prime_tower",                     1 },
            { "prime_tower_width",                      35 },
            { "wipe_tower_x",                           "50" },
            { "wipe_tower_y",                           "50" },
            { "preheat_time",                           0 }, // see the wait test above
            // Distinct enough that picking the wrong one is unambiguous.
            { "nozzle_temperature_initial_layer",       "215,215" },
            { "nozzle_temperature",                     "240,240" },
            { "wait_for_temp_on_wipe_tower",            1 },
        }),
        { { { "extruder", 1 } }, { { "extruder", 2 } } });

    std::vector<std::string> lines;
    std::istringstream gcode_stream(gcode);
    for (std::string line; std::getline(gcode_stream, line);)
        lines.emplace_back(std::move(line));
    // Temperature of an M104/M109, or -1 when the line is neither.
    const auto temp_of = [](const std::string& l) {
        if (l.rfind("M104", 0) != 0 && l.rfind("M109", 0) != 0)
            return -1;
        const size_t s = l.find('S');
        return s == std::string::npos ? -1 : std::stoi(l.substr(s + 1));
    };

    size_t start = lines.size(), end = lines.size();
    for (size_t i = 0; i < lines.size(); ++i) {
        if (start == lines.size() && lines[i].find("; CP PRIMING START") != std::string::npos)
            start = i;
        else if (start < lines.size() && lines[i].find("; CP PRIMING END") != std::string::npos) {
            end = i;
            break;
        }
    }
    REQUIRE(start < end);

    int checked_waits = 0;
    for (size_t i = start; i < end; ++i) {
        if (lines[i].find("_WAIT_FOR_TEMP_ON_WIPE_TOWER") == std::string::npos)
            continue;
        ++checked_waits;
        INFO("priming wait at line " << i + 1 << ": " << lines[i]);
        CHECK(temp_of(lines[i]) == 215); // the tower waits on the first layer temperature
        // The most recent set-temperature before it is the pre-heat, and must agree with it.
        int preheat = -1;
        for (size_t j = i; j-- > start;)
            if ((preheat = temp_of(lines[j])) != -1)
                break;
        CHECK(preheat == 215);
    }
    REQUIRE(checked_waits > 0); // the feature under test is active
}

// The temperature-wait park picks its side of the tower by testing bed containment with the
// tower position at psWipeTower generation time, while WipeTowerIntegration shifts the cached
// moves by the CURRENT position at export. Moving the tower normally invalidates only
// psSkirtBrim (tower gcode is position-independent), but the park makes it bed-relative, so a
// GUI-style move-and-reslice on the same Print must regenerate the tower — otherwise the stale
// park prints outside the bed. Contract: every tagged wait parks inside the printable area.
TEST_CASE("Wipe tower temperature-wait park is regenerated when the tower moves", "[MultiFilament]")
{
    // Two objects, one filament each: a toolchange (and a tagged wait) on every layer, like
    // the wait test above — but on a single-extruder machine profile: the synthetic
    // dual-extruder keys would drag in the extruder-variant expansion, which is not
    // idempotent on the default machine profile and would pollute the re-apply diff below.
    // Rectangle wall and no brim keep the tower-local footprint inside [0, 35], so the park
    // sits at the generator's 2mm side gap: local -2 or 37.
    DynamicPrintConfig config = multifilament_config(2, {
        { "single_extruder_multi_material", 0 },
        { "enable_prime_tower",             1 },
        { "prime_tower_width",              35 },
        { "wipe_tower_wall_type",           "rectangle" }, // the default rib bulges past the width
        { "prime_tower_brim_width",         0 },           // the default 3 widens the first-layer envelope
        { "printable_area",                 "0x0,200x0,200x200,0x200" },
        { "wipe_tower_x",                   "0" },
        { "wipe_tower_y",                   "50" },
        { "ooze_prevention",                1 },
        { "standby_temperature_delta",      -40 },
        { "wait_for_temp_on_wipe_tower",    1 },
    });
    // init_print force-sets this on its own copy; set it here too so the re-apply below
    // diffs in wipe_tower_x ONLY — the exact GUI increment under test.
    config.set_key_value("gcode_comments", new ConfigOptionBool(true));

    Print print;
    Model model;
    const std::vector<std::vector<ConfigBase::SetDeserializeItem>> overrides{
        { { "extruder", 1 } }, { { "extruder", 2 } } }; // object-level, see the wait test above
    init_print(std::vector<TriangleMesh>{ cube(20), cube(20) }, print, model, config, &overrides);

    const std::string         at_edge       = gcode(print);
    const std::vector<double> at_edge_parks = wait_park_xs(at_edge);
    REQUIRE(!at_edge_parks.empty()); // the feature under test is active
    for (double x : at_edge_parks) {
        INFO("wait park X " << x << " with the tower at x=0 on a 200mm bed");
        CHECK(x >= -0.05);
        CHECK(x <= 200.05);
    }
    REQUIRE(print.is_step_done(psWipeTower));

    // Move the tower to the right bed edge (164 + 35 = 199 keeps the body printable) and
    // re-apply on the SAME Print, as the GUI does. Base the re-apply on the print's own
    // resolved config so the diff is wipe_tower_x alone — re-applying the caller's config
    // would also diff the apply-time extruder normalization write-backs, and those keys
    // regenerate the tower for the wrong reason. The cached right-side park would export
    // at 164 + 37 = 201, off the bed; regeneration clamps the park against the bed edge.
    // Assemble the moved config exactly the way init_print assembled the first one — the
    // apply-time normalization is only idempotent when both applies start from the same
    // derivation, and any stray diff key would regenerate the tower for the wrong reason.
    config.set_deserialize_strict({ { "wipe_tower_x", "164" } });
    DynamicPrintConfig moved_config = DynamicPrintConfig::full_print_config();
    moved_config.apply(config);
    moved_config.set_key_value("gcode_comments", new ConfigOptionBool(true));
    print.apply(model, moved_config);
    CHECK_FALSE(print.is_step_done(psWipeTower)); // the move must re-generate the tower

    const std::string         moved       = gcode(print);
    const std::vector<double> moved_parks = wait_park_xs(moved);
    REQUIRE(!moved_parks.empty()); // the waits must survive the re-slice
    for (double x : moved_parks) {
        INFO("wait park X " << x << " with the tower at x=164 on a 200mm bed");
        CHECK(x >= -0.05);
        CHECK(x <= 200.05);
    }
}

// The flag-off half of the three tests above. Every site wait_for_temp_on_wipe_tower touches is
// guarded -- set_extruder's pre-toolchange preheat block and its post_toolchange skip,
// toolchange_Change's park, the interface-temp guard in WipeTower2::tool_change, and append_tcr2's
// tagged-M109 filter -- so with the option off the feature has to be inert and temperature emission
// has to stay exactly as it was before the option existed. That is pinned against a trace captured
// from main rather than against expectations written from the current code, which would be
// re-derived from the very code they are meant to guard.
//
// Note what main emits here, since it is easy to misread as a missing wait: with preheat_time set,
// the toolchange carries no blocking M109 at all. GCodeProcessor's backtrace moves the heat-up to
// an M104 preheat_time seconds earlier and demotes the in-place command, which is the entire point
// of preheating. The lead times below are what pin that placement.
TEST_CASE("Toolchange temperature commands are unchanged when the wipe tower wait is off", "[MultiFilament][Regression]")
{
    // 20x20x5 cubes at the default 0.2mm layer height are 25 layers, one filament each, so there is
    // a toolchange -- and a preheat ahead of it -- on every layer.
    const std::string gcode = slice_with_object_overrides(
        { make_cube(20., 20., 5.), make_cube(20., 20., 5.) },
        multifilament_config(2, {
            // These temperature-order fixtures require one filament on each physical tool.
            { "filament_map", "1,2" }, { "filament_map_mode", "Manual" },
            { "nozzle_diameter",                        "0.4,0.4" },
            { "printer_extruder_id",                    "1,2" },
            { "printer_extruder_variant",               "Direct Drive Standard;Direct Drive Standard" },
            { "extruder_printable_height",              "0,0" },
            { "single_extruder_multi_material",         0 },
            { "single_extruder_multi_material_priming", 1 }, // reaches toolchange_Change's priming path
            { "enable_prime_tower",                     1 },
            { "prime_tower_width",                      35 },
            { "wipe_tower_x",                           "50" },
            { "wipe_tower_y",                           "50" },
            // GCodeProcessor::apply_config enables the preheat backtrace on
            // ooze_prevention && preheat_time > 0 && !SEMM && filaments > 1. That is what puts an
            // M104 preheat_time seconds ahead of every Tn, and it also gives set_extruder's
            // standby/restore pair, which the option demotes and moves when it is on.
            { "ooze_prevention",                        1 },
            { "standby_temperature_delta",              -40 },
            { "preheat_time",                           30 },
            { "preheat_steps",                          1 },
            // enable_tower_interface_features is deliberately left off: the interface temperature
            // is observable only through a change_filament_gcode template that reads
            // new_filament_temp, since append_tcr2 strips the tower's own M109 for it, and the
            // default template here has none. The option's interface-temp guard is covered by the
            // enabled-path tests above instead.
            //
            // Distinct enough that a wrong pick between the two is unambiguous in the trace.
            { "nozzle_temperature_initial_layer",       "215,215" },
            { "nozzle_temperature",                     "240,240" },
            { "wait_for_temp_on_wipe_tower",            0 },
        }),
        // Object-level, so the used-filament count that gates the prime tower is derived from it.
        { { { "extruder", 1 } }, { { "extruder", 2 } } });

    const std::vector<std::string> trace = temperature_trace(gcode);
    REQUIRE(trace.size() > 1);
    CHECK(gcode.find("_WAIT_FOR_TEMP_ON_WIPE_TOWER") == std::string::npos);

    const std::string golden_path = std::string(TEST_DATA_DIR PATH_SEPARATOR "wipe_tower_temperature_trace_main.txt");

    // Regenerate by appending this test and its helpers to the same file on main (dropping the
    // wait_for_temp_on_wipe_tower key, which main's config does not know), rebuilding
    // fff_print_tests there, running it with ORCA_UPDATE_WIPE_TOWER_TEMP_TRACE=1, copying the file
    // it writes back here, and filling in the commit it was captured from.
    if (std::getenv("ORCA_UPDATE_WIPE_TOWER_TEMP_TRACE") != nullptr) {
        std::ofstream out(golden_path);
        REQUIRE(out.good());
        out << "# Temperature and tool-change commands of a wait_for_temp_on_wipe_tower-off slice,\n"
               "# captured from the main branch at <fill in the commit>. Regeneration is described\n"
               "# at the test that reads this file: \"Toolchange temperature commands are unchanged\n"
               "# when the wipe tower wait is off\" in tests/fff_print/test_multifilament.cpp.\n";
        for (const std::string& entry : trace)
            out << entry << "\n";
        WARN("Rewrote " << golden_path << " from this run; it no longer reflects main.");
        return;
    }

    std::vector<std::string> golden;
    {
        std::ifstream in(golden_path);
        INFO("reading " << golden_path);
        REQUIRE(in.good());
        for (std::string line; std::getline(in, line);) {
            if (!line.empty() && line.back() == '\r')
                line.pop_back();
            if (!line.empty() && line[0] != '#')
                golden.push_back(std::move(line));
        }
    }
    REQUIRE(!golden.empty());

    // Reported separately from the golden comparison below: it is a different failure.
    for (size_t i = 0; i < trace.size(); ++i) {
        const auto entry = parse_trace_entry(trace[i]);
        if (time_is_rounded_lead(entry))
            continue;
        INFO("at trace entry " << i + 1);
        INFO("  " << trace[i]);
        FAIL("\"time:\" is not its entry's \"lead\" rounded to a whole second");
    }

    const size_t common = std::min(trace.size(), golden.size());
    for (size_t i = 0; i < common; ++i) {
        if (trace_entries_match(trace[i], golden[i]))
            continue;
        // Report the first difference only: past it the two are misaligned and every later entry
        // would be reported as a difference too.
        INFO("first difference at trace entry " << i + 1);
        INFO("  main:   " << golden[i]);
        INFO("  branch: " << trace[i]);
        FAIL("temperature emission differs from main with wait_for_temp_on_wipe_tower off");
    }
    CHECK(trace.size() == golden.size());
}

// max_layer_height can be shorter than the extruder count (normalization sizes it to the
// filament count under single_extruder_multi_material). calc_max_layer_height() in ToolOrdering
// indexed it per-nozzle and read past the end. Shortened directly here to isolate that read;
// the other per-extruder keys stay extruder-length so slicing reaches the code under test.
TEST_CASE("Grouping write-back preserves unused trailing filament mappings", "[MultiFilament][Regression]")
{
    DynamicPrintConfig config = multifilament_config(2, {
        { "filament_map",        "1,1" },
        { "filament_volume_map", "0,0" },
        { "filament_nozzle_map", "0,0" },
    });
    Print print;
    Model model;
    init_print({cube(5)}, print, model, config);

    // A plan using only filament 1 can return a one-entry map even though the
    // project still has two filaments. Write-back must not discard filament 2.
    print.update_filament_maps_to_config({1}, {0}, {0});
    CHECK(print.get_filament_maps() == std::vector<int>({1, 1}));
    CHECK(print.get_filament_volume_maps() == std::vector<int>({0, 0}));
    CHECK(print.get_filament_nozzle_maps() == std::vector<int>({0, 0}));
    print.update_filament_maps_to_config({1}, {0}, {0});
    CHECK(print.get_filament_maps().size() == 2);
}

TEST_CASE("Multi-extruder slice stays in bounds with a short max_layer_height", "[MultiFilament]")
{
    DynamicPrintConfig config = multifilament_config(2);
    config.set_deserialize_strict({
        { "nozzle_diameter",           "0.4,0.4" },
        { "printer_extruder_id",       "1,2" },
        { "printer_extruder_variant",  "Direct Drive Standard,Direct Drive Standard" },
        { "extruder_printable_height", "0,0" },
        { "max_layer_height",          "0.3" }, // deliberately one entry short
    });
    Print print;
    init_and_process_print({ cube(20) }, print, config);
    REQUIRE_FALSE(print.objects().front()->layers().empty());
}



// Expose the real production overload to exercise malformed/missing inputs without
// bypassing Print's configured physical extruder context or duplicating lookup logic.
class FilamentLookupPrint : public Print {
public:
    using Print::get_config_index;
    using Print::FilamentIndexMap;
};

TEST_CASE("Filament lookup keeps exact and fallback columns owned by that filament", "[MultiFilament][PAFallback][Regression]")
{
    const ExtruderType drive = GENERATE(etDirectDrive, etBowden);
    const NozzleVolumeType volume = GENERATE(nvtStandard, nvtHighFlow);
    FilamentLookupPrint print;
    Model model;
    auto config = multifilament_config(2, {{"filament_map", "1,1"}});
    config.option<ConfigOptionEnumsGeneric>("extruder_type", true)->values = {drive};
    config.option<ConfigOptionEnumsGeneric>("nozzle_volume_type", true)->values = {volume};
    Test::init_print({cube(2)}, print, model, config);
    const std::string standard = get_extruder_variant_string(drive, nvtStandard);
    const std::string high = get_extruder_variant_string(drive, nvtHighFlow);
    const std::vector<int> owners{1, 1, 2, 2};
    const std::vector<std::string> variants{standard, high, standard, high};
    FilamentLookupPrint::FilamentIndexMap cache;
    const int exact = print.get_config_index(1, -1, variants, owners, cache);
    CHECK(exact == (volume == nvtStandard ? 2 : 3));
    cache.clear();
    const int fallback = print.get_config_index(1, -1, {standard, high, standard}, {1, 1, 2}, cache);
    CHECK(fallback == 2);
    CHECK(std::vector<int>{1, 1, 2}[fallback] == 2);
    cache.clear();
    CHECK(print.get_config_index(1, -1, {standard, high}, {1, 2}, cache) == 1);
}

TEST_CASE("Filament lookup rejects missing owners and incompatible fallback contexts", "[MultiFilament][PAFallback][Regression]")
{
    FilamentLookupPrint print;
    Model model;
    auto config = multifilament_config(2, {{"filament_map", "1,1"}});
    Test::init_print({cube(2)}, print, model, config);
    FilamentLookupPrint::FilamentIndexMap cache;
    CHECK_THROWS_AS(print.get_config_index(1, -1, {"Direct Drive Standard"}, {1}, cache), SlicingError);
    CHECK_THROWS_AS(print.get_config_index(1, -1, {"Bowden Standard"}, {2}, cache), SlicingError);
    CHECK_THROWS_AS(print.get_config_index(1, -1, {""}, {2}, cache), SlicingError);
    CHECK_THROWS_AS(print.get_config_index(1, -1, {}, {}, cache), SlicingError);
    CHECK_THROWS_AS(print.get_config_index(1, -1, {"Direct Drive Standard"}, {}, cache), SlicingError);
    CHECK_THROWS_AS(print.get_config_index(-1, -1, {"Direct Drive Standard"}, {1}, cache), SlicingError);
    FilamentLookupPrint unconfigured;
    CHECK_THROWS_AS(unconfigured.get_config_index(1, -1, {"Direct Drive Standard"}, {2}, cache), SlicingError);
    print.set_nozzle_group_result(std::make_shared<MultiNozzleUtils::LayeredNozzleGroupResult>());
    CHECK_THROWS_AS(print.get_filament_config_indx(1, 0), SlicingError);
}


TEST_CASE("Missing nozzle variants keep ordinary adaptive and start-code PA on their filament", "[MultiFilament][PAFallback][Regression]")
{
    const ExtruderType drive = GENERATE(etDirectDrive, etBowden);
    const bool adaptive = GENERATE(false, true);
    CAPTURE(drive, adaptive);
    const std::string standard = get_extruder_variant_string(drive, nvtStandard);
    const std::string high = get_extruder_variant_string(drive, nvtHighFlow);
    auto config = multifilament_config(2, {
        {"gcode_flavor", "klipper"}, {"filament_map", "1,1"},
        {"extruder_variant_list", standard + "," + high},
        {"printer_extruder_id", "1,1"}, {"printer_extruder_variant", standard + ";" + high},
        {"filament_extruder_variant", standard + ";" + high + ";" + standard},
        {"filament_self_index", "1,1,2"},
        {"enable_pressure_advance", "1,1,1"}, {"pressure_advance", "0.021,0.037,0.043"},
        {"adaptive_pressure_advance", adaptive ? "1,1,1" : "0,0,0"},
        {"sparse_infill_filament_id", 2}, {"internal_solid_filament_id", 2},
        {"top_surface_filament_id", 2}, {"bottom_surface_filament_id", 2},
        {"outer_wall_filament_id", 2}, {"inner_wall_filament_id", 2},
        {"enable_prime_tower", 0}, {"skirt_loops", 0}, {"brim_type", "no_brim"},
        {"machine_start_gcode", "; start pressure advance {pressure_advance[initial_extruder]}"},
    });
    config.option<ConfigOptionEnumsGeneric>("extruder_type", true)->values = {drive};
    config.option<ConfigOptionEnumsGeneric>("nozzle_volume_type", true)->values = {nvtHighFlow};
    config.option<ConfigOptionStrings>("adaptive_pressure_advance_model")->values = {
        constant_pressure_advance_model("0.012"), constant_pressure_advance_model("0.034"), constant_pressure_advance_model("0.056")};
    Print print;
    Model model;
    Test::init_print({cube(5)}, print, model, config);
    const std::string gcode = Test::gcode(print);
    std::set<std::string> expected{"0.043"};
    if (adaptive)
        expected.insert("0.056");
    CHECK(pressure_advance_values(gcode) == expected);
    CHECK(gcode.find("; start pressure advance 0.043\n") != std::string::npos);
    const int index = print.get_filament_config_indx(1, 0);
    CHECK(print.config().filament_self_index.get_at(index) == 2);
    CHECK_THAT(print.config().pressure_advance.get_at(index), Catch::Matchers::WithinAbs(0.043, 1e-9));
}


TEST_CASE("The multifilament fixture preserves default ownership and explicit variant tables", "[MultiFilament][PAFallback][Regression]")
{
    auto defaults = multifilament_config(2, {{"pressure_advance", "0.021,0.043"}});
    CHECK(defaults.option<ConfigOptionInts>("filament_self_index")->values == std::vector<int>{1, 2});
    CHECK(defaults.option<ConfigOptionStrings>("filament_extruder_variant")->values ==
          std::vector<std::string>{"Direct Drive Standard", "Direct Drive Standard"});
    CHECK(defaults.opt_serialize("pressure_advance") == "0.021,0.043");
    auto explicit_table = multifilament_config(2, {
        {"filament_self_index", "1,1,2,2"},
        {"filament_extruder_variant", "Direct Drive Standard;Direct Drive High Flow;Bowden Standard;Bowden High Flow"},
        {"filament_map", "2,1"}, {"pressure_advance", "0.021,0.037,0.043,0.049"},
    });
    CHECK(explicit_table.option<ConfigOptionInts>("filament_self_index")->values == std::vector<int>{1, 1, 2, 2});
    CHECK(explicit_table.option<ConfigOptionStrings>("filament_extruder_variant")->values ==
          std::vector<std::string>{"Direct Drive Standard", "Direct Drive High Flow", "Bowden Standard", "Bowden High Flow"});
    CHECK(explicit_table.option<ConfigOptionInts>("filament_map")->values == std::vector<int>{2, 1});
    CHECK(explicit_table.opt_serialize("pressure_advance") == "0.021,0.037,0.043,0.049");
    auto invalid = multifilament_config(2, {
        {"filament_self_index", "1"}, {"filament_extruder_variant", "Direct Drive Standard"},
    });
    CHECK(invalid.option<ConfigOptionInts>("filament_self_index")->values == std::vector<int>{1});
    CHECK(invalid.option<ConfigOptionStrings>("filament_extruder_variant")->values.size() == 1);
    FilamentLookupPrint print;
    Model model;
    Test::init_print({cube(2)}, print, model, invalid);
    FilamentLookupPrint::FilamentIndexMap cache;
    CHECK_THROWS_AS(print.get_config_index(1, -1, {"Direct Drive Standard"}, {1}, cache), SlicingError);
}


TEST_CASE("Two-tool slicing preserves fallback precedence before gathering filament columns", "[MultiFilament][PAProducer][Regression]")
{
    const ExtruderType drive = GENERATE(etDirectDrive, etBowden);
    const bool adaptive = GENERATE(false, true);
    const bool scalar_flow = GENERATE(false, true);
    const int scenario = GENERATE(0, 1, 2, 3, 4, 5, 6, 7, 8);
    CAPTURE(drive, adaptive, scenario, scalar_flow);
    const std::string standard = get_extruder_variant_string(drive, nvtStandard);
    const std::string high = get_extruder_variant_string(drive, nvtHighFlow);
    const std::string tpu = get_extruder_variant_string(drive, nvtTPUHighFlow);
    const std::string incompatible = get_extruder_variant_string(drive == etDirectDrive ? etBowden : etDirectDrive, nvtStandard);
    std::vector<std::string> variants{"Direct Drive Standard"};
    std::vector<int> owners{1};
    std::vector<double> pa{0.021};
    std::vector<std::string> models{constant_pressure_advance_model("0.012")};
    const auto column = [&](const std::string &variant, double value, const std::string &prediction) {
        variants.push_back(variant); owners.push_back(2); pa.push_back(value);
        models.push_back(constant_pressure_advance_model(prediction));
    };
    if (scenario == 0) { column(tpu, .067, "0.089"); column(standard, .043, "0.056"); }
    if (scenario == 1) { column(incompatible, .091, "0.099"); column(standard, .043, "0.056"); }
    if (scenario == 2) { column(standard, .043, "0.056"); column(high, .049, "0.078"); }
    if (scenario == 3) { column(high, .049, "0.078"); column(standard, .043, "0.056"); }
    if (scenario == 4) column(tpu, .067, "0.089");
    if (scenario == 5) { column(standard, .043, "0.056"); column(tpu, .067, "0.089"); }
    if (scenario == 6) { column(tpu, .067, "0.089"); column(standard, .043, "0.056"); }
    if (scenario == 7) column(incompatible, .091, "0.099");
    // Scenario 8 deliberately defines no column owned by filament 2.
    auto config = multifilament_config(2, {
        {"gcode_flavor", "klipper"}, {"nozzle_diameter", "0.4,0.4"},
        {"single_extruder_multi_material", 0}, {"filament_map", "1,2"}, {"filament_map_mode", "Manual"},
        {"printer_extruder_id", "1,2"}, {"printer_extruder_variant", "Direct Drive Standard;" + standard},
        {"extruder_variant_list", "Direct Drive Standard;" + standard + "," + high + "," + tpu},
        {"outer_wall_filament_id", 2}, {"inner_wall_filament_id", 2}, {"sparse_infill_filament_id", 2},
        {"internal_solid_filament_id", 2}, {"top_surface_filament_id", 2}, {"bottom_surface_filament_id", 2},
        {"enable_prime_tower", 0}, {"skirt_loops", 0}, {"brim_type", "no_brim"},
        {"machine_start_gcode", "; fallback PA {pressure_advance[initial_extruder]}"},
        {"filament_flow_ratio", scalar_flow ? "0.95" : "0.99,0.95"},
    });
    config.option<ConfigOptionEnumsGeneric>("extruder_type", true)->values = {etDirectDrive, drive};
    config.option<ConfigOptionEnumsGeneric>("nozzle_volume_type", true)->values = {
        nvtStandard, scenario == 5 ? nvtTPUHighFlow : scenario == 6 ? nvtHybrid : nvtHighFlow};
    config.option<ConfigOptionInts>("filament_volume_map", true)->values = {nvtStandard, nvtStandard};
    config.option<ConfigOptionStrings>("filament_extruder_variant", true)->values = variants;
    config.option<ConfigOptionInts>("filament_self_index", true)->values = owners;
    config.option<ConfigOptionFloats>("pressure_advance", true)->values = pa;
    config.option<ConfigOptionBools>("enable_pressure_advance", true)->values.assign(pa.size(), true);
    config.option<ConfigOptionBools>("adaptive_pressure_advance", true)->values.assign(pa.size(), adaptive);
    config.option<ConfigOptionStrings>("adaptive_pressure_advance_model", true)->values = models;
    Print print;
    Model model;
    const auto slice = [&]() { Test::init_print({cube(3)}, print, model, config); return Test::gcode(print); };
    if (scenario >= 7) {
        CHECK_THROWS_AS(slice(), SlicingError);
        return;
    }
    const std::string gcode = slice();
    const std::string expected = scenario == 2 || scenario == 3 ? "0.049" : scenario == 4 || scenario == 5 ? "0.067" : "0.043";
    const std::string prediction = expected == "0.049" ? "0.078" : expected == "0.067" ? "0.089" : "0.056";
    std::set<std::string> expected_values{expected};
    if (adaptive) expected_values.insert(prediction);
    CHECK(pressure_advance_values(gcode) == expected_values);
    CHECK(gcode.find("; fallback PA " + expected + "\n") != std::string::npos);
    const int selected = print.get_filament_config_indx(1, 0);
    CHECK(print.config().filament_self_index.get_at(selected) == 2);
    CHECK_THAT(print.config().pressure_advance.get_at(selected), Catch::Matchers::WithinAbs(std::stod(expected), 1e-9));
    CHECK(print.config().adaptive_pressure_advance_model.get_at(selected) == constant_pressure_advance_model(prediction));
    CHECK_THAT(print.config().filament_flow_ratio.get_at(selected), Catch::Matchers::WithinAbs(.95, 1e-9));
}


TEST_CASE("Apply distinguishes absent legacy owners from explicit malformed ownership", "[MultiFilament][PARawOwners][Regression]")
{
    const int malformed = GENERATE(0, 1, 2, 3, 4, 5);
    CAPTURE(malformed);
    auto config = multifilament_config(2, {
        {"filament_map", "1,1"}, {"gcode_flavor", "klipper"},
        {"pressure_advance", "0.021,0.043"}, {"enable_pressure_advance", "1,1"},
        {"outer_wall_filament_id", 2}, {"inner_wall_filament_id", 2}, {"sparse_infill_filament_id", 2},
        {"internal_solid_filament_id", 2}, {"top_surface_filament_id", 2}, {"bottom_surface_filament_id", 2},
        {"skirt_loops", 0}, {"brim_type", "no_brim"}, {"enable_prime_tower", 0},
        {"machine_start_gcode", "; legacy PA {pressure_advance[initial_extruder]}"},
    });
    if (malformed == 0 || malformed == 5) config.erase("filament_self_index");
    else config.option<ConfigOptionInts>("filament_self_index", true)->values =
        malformed == 1 ? std::vector<int>{1} : malformed == 2 ? std::vector<int>{1, 0} :
        malformed == 3 ? std::vector<int>{1, -1} : std::vector<int>{};
    if (malformed == 5)
        config.option<ConfigOptionStrings>("filament_extruder_variant", true)->values = {"Direct Drive Standard"};
    Print print;
    Model model;
    auto *object = model.add_object();
    object->add_volume(cube(2));
    object->add_instance();
    // Call the public boundary directly: init_print merges defaults and would
    // turn a truly absent owner option back into the default singleton {1}.
    if (malformed == 0) {
        print.apply(model, config);
        const std::string gcode = Test::gcode(print);
        CHECK(pressure_advance_values(gcode) == std::set<std::string>{"0.043"});
        CHECK(gcode.find("; legacy PA 0.043\n") != std::string::npos);
        const int index = print.get_filament_config_indx(1, 0);
        CHECK(print.config().filament_self_index.get_at(index) == 2);
    } else {
        CHECK_THROWS_AS(print.apply(model, config), SlicingError);
    }
}

TEST_CASE("Apply replays dynamic slots with the same filament fallback policy", "[MultiFilament][PAProducer][Regression]")
{
    auto config = multifilament_config(2, {
        {"nozzle_diameter", "0.4,0.4"}, {"filament_map", "1,2"},
        {"printer_extruder_id", "1,2"}, {"printer_extruder_variant", "Direct Drive Standard;Direct Drive High Flow"},
        {"extruder_variant_list", "Direct Drive Standard;Direct Drive High Flow"},
        {"filament_extruder_variant", "Direct Drive Standard;Direct Drive TPU High Flow;Direct Drive Standard"},
        {"filament_self_index", "1,2,2"}, {"pressure_advance", "0.021,0.067,0.043"},
    });
    config.option<ConfigOptionEnumsGeneric>("extruder_type", true)->values = {etDirectDrive, etDirectDrive};
    config.option<ConfigOptionEnumsGeneric>("nozzle_volume_type", true)->values = {nvtStandard, nvtHighFlow};
    const std::vector<MultiNozzleUtils::NozzleInfo> nozzles{
        {"0.4", nvtStandard, 0, 0}, {"0.4", nvtHighFlow, 1, 1}};
    auto plan = MultiNozzleUtils::LayeredNozzleGroupResult::create(
        std::vector<std::vector<int>>{{0, 0}, {0, 1}}, nozzles, {0, 1}, {});
    REQUIRE(plan.has_value());
    REQUIRE(plan->is_support_dynamic_nozzle_map());
    Print print;
    print.set_nozzle_group_result(std::make_shared<MultiNozzleUtils::LayeredNozzleGroupResult>(*plan));
    Model model;
    Test::init_print({cube(2)}, print, model, config);
    const auto &ids = print.config().filament_self_index.values;
    CHECK(ids == std::vector<int>{1, 2, 2});
    CHECK(print.config().filament_extruder_variant.values ==
          std::vector<std::string>{"Direct Drive Standard", "Direct Drive Standard", "Direct Drive Standard"});
    CHECK(print.config().pressure_advance.values == std::vector<double>{.021, .043, .043});
    for (const int layer : {0, 1}) {
        const int index = print.get_filament_config_indx(1, layer);
        CHECK(ids.at(index) == 2);
        CHECK_THAT(print.config().pressure_advance.get_at(index), Catch::Matchers::WithinAbs(.043, 1e-9));
    }
}


namespace {
// Mirror the CLI's post-default-merge boundary so this regression builds in the ordinary FFF suite.
// The focused runner checks this body against the production block and removes only its new call
// for the negative control. It does not substitute the slicing or G-code implementation.
void legacy_column_cli_config(DynamicPrintConfig &m_print_config, int filament_count)
{
    FullPrintConfig fff_print_config;
        fff_print_config.apply(m_print_config, true);
        m_print_config.apply(fff_print_config, true);
        if (filament_count > 0)
            ensure_filament_variant_columns(m_print_config, size_t(filament_count));
        //ORCA: an option no preset or project defines has just come in as its single default value, and a
        //      command line override may hold one value per filament.
        normalize_filament_values_to_variants(m_print_config);
}
} // namespace

// Peak volumetric flow in mm3/s of each tool's straight wall moves over 1 mm (needs gcode_comments).
static std::map<int, double> legacy_column_peak_wall_flow(const std::string& gcode, const DynamicPrintConfig& config)
{
    const auto*           diameters = config.option<ConfigOptionFloats>("filament_diameter");
    REQUIRE(diameters != nullptr);
    std::map<int, double> peak_flow;
    int                   tool = 0;
    bool                  wall = false;
    GCodeReader           reader;
    reader.apply_config(config); // dist_E() needs the E mode the G-code was written in
    reader.parse_buffer(gcode, [&](GCodeReader& self, const GCodeReader::GCodeLine& line) {
        const std::string cmd(line.cmd());
        if (cmd.size() >= 2 && cmd[0] == 'T' && std::isdigit((unsigned char) cmd[1])) {
            const int selected = std::stoi(cmd.substr(1));
            // A tool number at or above the filament count is a marker (Bambu's T255, T1000), not a tool.
            if (selected < (int) diameters->size()) {
                tool = selected;
                wall = false; // the marker before a tool change belongs to the old tool
            }
            return;
        }
        const std::string_view comment = line.comment();
        if (comment.find("LAYER_CHANGE") != std::string_view::npos || comment.find("CHANGE_LAYER") != std::string_view::npos)
            wall = false; // the marker before a layer change belongs to the old layer
        if (comment.find("FEATURE:") != std::string_view::npos || comment.find("TYPE:") != std::string_view::npos)
            wall = comment.find("Outer wall") != std::string_view::npos || comment.find("Inner wall") != std::string_view::npos;
        // dist_XY() measures the chord, so only G1 gives a true length. E is written to a few
        // decimals, so a short segment's flow is mostly rounding error.
        if (!wall || !line.cmd_is("G1") || line.dist_E(self) <= 0 || line.dist_XY(self) < 1.0)
            return;
        const double diameter      = diameters->get_at(tool);
        const double filament_area = 0.25 * PI * diameter * diameter;
        const double flow          = line.dist_E(self) * filament_area / line.dist_XY(self) * line.new_F(self) / 60.0;
        peak_flow[tool]            = std::max(peak_flow[tool], flow);
    });
    return peak_flow;
}


namespace {
DynamicPrintConfig legacy_column_fixture(bool complete_columns)
{
    auto config = multifilament_config(2, {
        {"filament_settings_id", "legacy_custom_a;legacy_custom_b"},
        {"filament_max_volumetric_speed", "20,2"},
        {"filament_self_index", "1,2"},
        {"filament_extruder_variant", "Direct Drive Standard"},
        {"layer_height", "0.2"}, {"wall_loops", 2},
        {"outer_wall_line_width", "0.42"}, {"inner_wall_line_width", "0.42"},
        {"inner_wall_speed", "200"}, {"outer_wall_speed", "200"},
        {"enable_overhang_speed", 0}, {"slow_down_for_layer_cooling", 0},
        {"slow_down_layers", 0}, {"skirt_loops", 0}, {"brim_type", "no_brim"},
        {"machine_start_gcode", "; filament 2 cap {filament_max_volumetric_speed[1]}"},
    });
    if (complete_columns)
        config.option<ConfigOptionStrings>("filament_extruder_variant", true)->values =
            {"Direct Drive Standard", "Direct Drive Standard"};
    return config;
}
std::string legacy_column_slice(const DynamicPrintConfig& config)
{
    return slice_with_object_overrides({make_cube(20.,20.,4.),make_cube(20.,20.,4.)}, config,
        {{{"extruder",1}},{{"extruder",2}}});
}
void check_legacy_column_flow(const std::string& gcode, const DynamicPrintConfig& config)
{
    const auto flow = legacy_column_peak_wall_flow(gcode,config);
    REQUIRE(flow.count(0)==1);
    REQUIRE(flow.count(1)==1);
    UNSCOPED_INFO("filament 1 peak "<<flow.at(0)<<"; filament 2 peak "<<flow.at(1)<<" mm3/s");
    std::cout<<"FILAMENT_FLOW tool0="<<flow.at(0)<<" tool1="<<flow.at(1)<<"\n";
    CHECK(flow.at(0)>10.0);
    CHECK_THAT(flow.at(1),Catch::Matchers::WithinRel(2.0,0.01));
    const std::string tag="; filament 2 cap ";const auto at=gcode.find(tag);
    REQUIRE(at!=std::string::npos);
    CHECK_THAT(std::stod(gcode.substr(at+tag.size())),Catch::Matchers::WithinRel(2.0,0.01));
}
}
TEST_CASE("Legacy per-filament settings slice with independent flow limits", "[MultiFilament][FilamentColumnsRepro]")
{
    auto config=legacy_column_fixture(false);
    REQUIRE(config.option<ConfigOptionInts>("filament_self_index")->values==std::vector<int>{1,2});
    REQUIRE(config.option<ConfigOptionStrings>("filament_extruder_variant")->size()==1);
    legacy_column_cli_config(config, 2);
    check_legacy_column_flow(legacy_column_slice(config),config);
}
TEST_CASE("Complete per-filament columns keep independent flow limits", "[MultiFilament][FilamentColumnsControl]")
{
    auto config=legacy_column_fixture(true);
    REQUIRE(config.option<ConfigOptionStrings>("filament_extruder_variant")->size()==2);
    legacy_column_cli_config(config, 2);
    check_legacy_column_flow(legacy_column_slice(config),config);
}
TEST_CASE("A short legacy variant list is rejected without silently borrowing settings", "[MultiFilament][FilamentColumnsCharacterization]")
{
    const auto config=legacy_column_fixture(false);
    CHECK_THROWS_AS(legacy_column_slice(config),SlicingError);
}

TEST_CASE("Legacy column repair cannot turn Direct Drive metadata into Bowden identity", "[MultiFilament][FilamentColumnsIdentity]")
{
    auto config = legacy_column_fixture(false);
    config.option<ConfigOptionEnumsGeneric>("extruder_type", true)->values = {etBowden};
    config.option<ConfigOptionStrings>("extruder_variant_list", true)->values = {"Bowden Standard"};
    config.option<ConfigOptionStrings>("printer_extruder_variant", true)->values = {"Bowden Standard"};
    legacy_column_cli_config(config, 2);
    REQUIRE(config.option<ConfigOptionStrings>("filament_extruder_variant")->size() == 2);
    CHECK_THROWS_AS(legacy_column_slice(config), SlicingError);
}


TEST_CASE("The travel to the next object keeps the height left by a filament change", "[MultiFilament][SequentialToolchange][Regression]")
{
    const int cube_size = 4;
    const double z_hop = 0.4;
    const double change_lift = GENERATE(0., 0.4, 3.);
    const double z_offset = GENERATE(-0.15, 0., 0.2);
    CAPTURE(change_lift, z_offset);
    auto config = multifilament_config(2, {
        {"gcode_flavor", "klipper"}, {"layer_height", 0.2}, {"initial_layer_print_height", 0.2},
        {"z_hop", z_hop}, {"z_offset", z_offset}, {"enable_prime_tower", 0},
        {"print_sequence", "by object"}, {"skirt_loops", 0}, {"brim_type", "no_brim"},
        {"change_filament_gcode", "G1 Z{max_layer_z + " + std::to_string(change_lift) + "} ; sequential tool-change height"},
    });
    const auto output = slice_with_object_overrides({cube(cube_size),cube(cube_size)}, config,
                                                   {{},{{"extruder","2"}}});
    double last_transition_z = -1.;
    bool awaiting_travel = false;
    unsigned changes = 0;
    GCodeReader reader;
    reader.parse_buffer(output, [&](GCodeReader&, const GCodeReader::GCodeLine& line) {
        if (!line.cmd_is("G1") && !line.cmd_is("G0")) return;
        if (line.comment().find("sequential tool-change height") != std::string_view::npos) {
            last_transition_z = -1.; awaiting_travel = true; ++changes;
        } else if (awaiting_travel) {
            if (line.has_x() || line.has_y()) awaiting_travel = false;
            else if (line.has_z()) last_transition_z = line.z();
        }
    });
    REQUIRE(changes >= 2);
    REQUIRE_FALSE(awaiting_travel);
    CHECK(last_transition_z >= cube_size + std::max(change_lift,z_hop) - EPSILON);
}
