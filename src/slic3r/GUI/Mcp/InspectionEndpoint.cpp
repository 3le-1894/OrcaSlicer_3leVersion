#include "InspectionEndpoint.hpp"
#include "InspectionCore.hpp"
#include "McpHttpServer.hpp"
#include "McpToken.hpp"

#include "slic3r/GUI/GUI_App.hpp"
#include "slic3r/GUI/Plater.hpp"
#include "slic3r/GUI/PartPlate.hpp"
#include "slic3r/GUI/DeviceCore/DevManager.h"
#include "libslic3r/CustomPlate.hpp"
#include "libslic3r/Utils.hpp"

#include <boost/filesystem/path.hpp>
#include <stdexcept>
#include <wx/thread.h>
#include <wx/dialog.h>
#include <wx/toplevel.h>
#ifdef _WIN32
#include <windows.h>
#else
#include <unistd.h>
#endif

namespace Slic3r { namespace GUI { namespace Mcp {
using nlohmann::json;

namespace {
// Bound every string as well as the number of rows; never dump a preset's full config.
std::string bounded(std::string value) { return value.size() <= 4096 ? value : "[value too long]"; }

json approved_settings(const DynamicPrintConfig& config, const std::string& target)
{
    json out = json::object();
    for (const auto& key : InspectionCore::setting_keys(target))
        if (const ConfigOption* option = config.option(key))
            out[key] = bounded(option->serialize());
    return out;
}

json preset_identity(const Preset& preset)
{
    return {{"name", bounded(preset.name)}, {"alias", bounded(preset.alias)},
            {"compatible", preset.is_compatible}, {"visible", preset.is_visible}, {"system", preset.is_system}};
}

json preset_rows(const PresetCollection& collection)
{
    json rows = json::array();
    for (const Preset& preset : collection) {
        if (rows.size() >= InspectionCore::max_items)
            break;
        rows.push_back(preset_identity(preset));
    }
    return rows;
}

// A recipe describes saved material settings, not a claim about actual bed-contacting material
// or final composed G-code Z. Reading it never validates by mutating or normalizing the config.
json custom_recipe(const DynamicPrintConfig& printer, const std::string& id)
{
    if (printer.opt_enum<GCodeFlavor>("gcode_flavor") != gcfKlipper || id.empty())
        return nullptr;
    try {
        const auto& profiles = printer.opt_string("custom_plate_profiles");
        if (profiles.size() > (256u << 10))
            return {{"error", "Custom plate table exceeds the inspection limit"}};
        const auto plate = find_custom_plate(profiles, id);
        if (plate.materials.size() > 64)
            return {{"error", "Custom plate material count exceeds the inspection limit"}};
        json materials = json::object();
        for (const auto& row : plate.materials)
            materials[bounded(row.first)] = {{"first_layer_temperature", row.second.first_layer_temperature},
                                             {"temperature", row.second.temperature}, {"z_adjustment", row.second.z_adjustment}};
        return {{"id", bounded(plate.id)}, {"name", bounded(plate.name)}, {"material_recipes", std::move(materials)}};
    } catch (const std::exception&) {
        return {{"error", "Selected custom plate is missing or invalid; configuration was not changed"}};
    }
}

json capture()
{
    auto& app = wxGetApp();
    auto& bundle = *app.preset_bundle;
    auto& plates = app.plater()->get_partplate_list();
    const auto& printer = bundle.printers.get_edited_preset();
    const auto& process = bundle.prints.get_edited_preset();
    const std::string project_id = bundle.project_config.has("custom_plate_id") ? bundle.project_config.opt_string("custom_plate_id") : "";
    json snapshot;
    snapshot["app"] = {{"printer", preset_identity(printer)}, {"process", preset_identity(process)},
                        {"filament_slot_count", bundle.filament_presets.size()}, {"plate_count", plates.get_plate_count()},
                        {"current_plate", plates.get_curr_plate_index() + 1}};
    auto* devices = app.getDeviceManager();
    auto* connected = devices ? devices->get_selected_machine() : nullptr;
    snapshot["app"]["connected_printer_name"] = connected ? json(bounded(connected->get_dev_name())) : json();
    snapshot["settings"]["printer"] = approved_settings(printer.config, "printer");
    snapshot["settings"]["process"] = approved_settings(process.config, "process");
    snapshot["settings"]["project"] = approved_settings(bundle.project_config, "project");
    snapshot["settings"]["filament"] = json::array();
    for (const auto& name : bundle.filament_presets) {
        if (snapshot["settings"]["filament"].size() >= 64)
            break;
        const auto& collection = bundle.filaments;
        const Preset* filament = name == collection.get_selected_preset().name ? &collection.get_edited_preset() : collection.find_preset(name, false);
        snapshot["settings"]["filament"].push_back(filament ? approved_settings(filament->config, "filament") : json::object());
    }
    snapshot["presets"] = {{"printer", preset_rows(bundle.printers)}, {"process", preset_rows(bundle.prints)},
                           {"filament", preset_rows(bundle.filaments)}};
    snapshot["preset_counts"] = {{"printer", bundle.printers.size()}, {"process", bundle.prints.size()}, {"filament", bundle.filaments.size()}};
    snapshot["plate_count"] = plates.get_plate_count();
    snapshot["plates"] = json::array();
    for (int i = 0; i < plates.get_plate_count() && i < InspectionCore::max_items; ++i) {
        auto* plate = plates.get_plate(i);
        if (!plate)
            throw std::runtime_error("Plate list is unavailable");
        const auto* config = plate->config();
        const bool inherited = !config->has("custom_plate_id");
        const std::string id = inherited ? project_id : config->opt_string("custom_plate_id");
        snapshot["plates"].push_back({{"id", i + 1}, {"name", bounded(plate->get_plate_name())},
                                      {"sliced", plate->is_slice_result_valid()},
                                      {"bed_type", int(plate->get_bed_type(true))}, {"custom_plate_id", bounded(id)},
                                      {"custom_plate_inherited", inherited}, {"custom_plate", custom_recipe(printer.config, id)}});
    }
    return snapshot;
}
}

InspectionEndpoint::InspectionEndpoint() : m_timer(this), m_core(std::make_shared<InspectionCore>())
{
    Bind(wxEVT_TIMER, [this](wxTimerEvent&) { refresh(); }, m_timer.GetId());
}

InspectionEndpoint::~InspectionEndpoint() { stop(); }

void InspectionEndpoint::refresh()
{
    wxASSERT(wxIsMainThread());
    auto& app = wxGetApp();
    if (app.is_closing() || app.is_recreating_gui() || !app.preset_bundle || !app.plater()) {
        m_core->invalidate();
        return;
    }
    // Do not inspect an owner paused in a nested modal transaction.
    for (auto* window : wxTopLevelWindows)
        if (const auto* dialog = dynamic_cast<wxDialog*>(window); dialog && dialog->IsModal()) {
            m_core->invalidate();
            return;
        }
    try {
        m_core->publish(capture());
    } catch (const std::exception&) {
        m_core->invalidate();
    }
}

bool InspectionEndpoint::start(unsigned short port, std::string& error)
{
    wxASSERT(wxIsMainThread());
    // This is a distinct namespace from a future full MCP installation. It has no takeover path.
    m_datadir = data_dir();
    refresh();
    const std::string token = load_or_create_token(boost::filesystem::path(m_datadir), error);
    if (token.empty())
        return false;
    auto core = m_core;
    ServerInfo info;
    info.name = "orcaslicer-inspection";
    info.title = "OrcaSlicer inspection only";
    info.version = "0.1.0";
    info.instructions = "Cached read-only inspection. Check snapshot_age_ms; no edits, scripts, slicing, uploads or printer commands are available.";
    auto protocol = std::make_shared<McpProtocol>(core->catalog(), *core, std::move(info));
    HttpLimits limits;
    limits.max_body = 64u << 10;
    limits.max_connections = 8;
    m_http = std::make_unique<McpHttpServer>(token, [core, protocol](const PostRequest& request) { return protocol->handle_post(request); }, limits);
    if (!m_http->start(port, error))
        return false;
#ifdef _WIN32
    const auto pid = GetCurrentProcessId();
#else
    const auto pid = getpid();
#endif
    if (!write_discovery(boost::filesystem::path(m_datadir),
                         {{"url", "http://127.0.0.1:" + std::to_string(m_http->port()) + "/mcp"}, {"port", m_http->port()},
                          {"pid", pid}, {"version", "0.1.0"}, {"token", token}, {"inspection_only", true}}, error)) {
        m_http->stop();
        return false;
    }
    m_owns_discovery = true;
    m_timer.Start(1000);
    return true;
}

void InspectionEndpoint::stop()
{
    wxASSERT(wxIsMainThread());
    m_timer.Stop();
    m_core->stop();
    if (m_http)
        m_http->stop(); // Handlers read only the cache; none can wait for this GUI thread.
    if (m_owns_discovery) {
        remove_discovery(boost::filesystem::path(m_datadir));
        m_owns_discovery = false;
    }
}

}}} // namespace Slic3r::GUI::Mcp
