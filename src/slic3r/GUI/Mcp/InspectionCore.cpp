#include "InspectionCore.hpp"
#include "McpArguments.hpp"

#include <algorithm>
#include <charconv>
#include <stdexcept>

namespace Slic3r { namespace GUI { namespace Mcp {
using nlohmann::json;

namespace {
json object_schema(json properties, json required = json::array())
{
    return {{"type", "object"}, {"properties", std::move(properties)},
            {"required", std::move(required)}, {"additionalProperties", false}};
}

json paging_schema(json extra = json::object(), json required = json::array())
{
    extra["offset"] = {{"type", "integer"}, {"minimum", 0}, {"maximum", InspectionCore::max_items}};
    extra["limit"] = {{"type", "integer"}, {"minimum", 1}, {"maximum", 100}};
    return object_schema(std::move(extra), std::move(required));
}

json page(const json& items, const json& args)
{
    json out = json::array();
    const size_t start = size_t(args.value("offset", 0)), limit = size_t(args.value("limit", 100));
    for (size_t i = start; i < items.size() && out.size() < limit; ++i)
        out.push_back(items[i]);
    return {{"items", std::move(out)}, {"cached_count", items.size()}, {"offset", start}};
}
}

InspectionCore::InspectionCore()
{
    const auto add = [this](const char* name, const char* description, json schema) {
        NativeCommand c;
        c.key = name;
        c.description = description;
        c.input_schema = std::move(schema);
        c.listed = c.read_only = c.idempotent = c.inline_call = true;
        c.journal = false;
        c.guard = GuardClass::Inspect;
        m_catalog.add(std::move(c));
    };
    add("app_state", "Read the cached application selection and counts. Never activates a window.", object_schema(json::object()));
    add("plate_list", "Read cached plates, their custom plate IDs and material recipes. Never slices or changes selection.", paging_schema());
    add("preset_list", "Read installed preset identities without selecting or synchronizing them.",
        paging_schema({{"type", {{"type", "string"}, {"enum", {"printer", "process", "filament"}}}}}, {"type"}));
    add("settings_get", "Read only approved cached settings. Values use Orca's serialized representation; no credentials, paths or G-code.",
        object_schema({{"target", {{"type", "string"}, {"enum", {"printer", "process", "filament", "project"}}}},
                       {"keys", {{"type", "array"}, {"minItems", 1}, {"maxItems", 16}, {"items", {{"type", "string"}}}}},
                       {"slot", {{"type", "integer"}, {"minimum", 1}, {"maximum", 64}}}}, {"target", "keys"}));
    m_catalog.seal();
}

const std::vector<std::string>& InspectionCore::setting_keys(const std::string& target)
{
    static const std::vector<std::string> printer{"printer_model", "nozzle_diameter", "gcode_flavor"};
    static const std::vector<std::string> process{"layer_height", "wall_loops", "sparse_infill_density", "sparse_infill_pattern"};
    static const std::vector<std::string> filament{"filament_type", "filament_cost", "filament_density", "nozzle_temperature", "nozzle_temperature_initial_layer"};
    static const std::vector<std::string> project{"curr_bed_type", "custom_plate_id"};
    static const std::vector<std::string> none;
    return target == "printer" ? printer : target == "process" ? process : target == "filament" ? filament : target == "project" ? project : none;
}

std::optional<uint16_t> InspectionCore::requested_port(const char* value)
{
    if (value == nullptr)
        return std::nullopt;
    const std::string text(value);
    unsigned port = 0;
    const auto result = std::from_chars(text.data(), text.data() + text.size(), port);
    if (text.empty() || result.ec != std::errc() || result.ptr != text.data() + text.size() || port == 0 || port > 65535)
        throw std::invalid_argument("ORCA_MCP_INSPECTION_PORT must be an integer from 1 to 65535");
    return uint16_t(port);
}

void InspectionCore::publish(json snapshot, Clock::time_point captured)
{
    if (snapshot.dump().size() > (4u << 20)) {
        invalidate();
        return;
    }
    std::lock_guard<std::mutex> lock(m_mutex);
    if (!m_stopped) {
        m_snapshot = std::move(snapshot);
        m_captured = captured;
        ++m_sequence;
    }
}

void InspectionCore::invalidate()
{
    std::lock_guard<std::mutex> lock(m_mutex);
    m_snapshot = nullptr;
}

void InspectionCore::stop()
{
    std::lock_guard<std::mutex> lock(m_mutex);
    m_stopped = true;
    m_snapshot = nullptr;
}

ToolResult InspectionCore::call(const NativeCommand& requested, const json& args, const json&)
{
    // Dispatch resolves only this sealed catalog, never a caller-supplied handler or command source.
    const NativeCommand* command = m_catalog.find(requested.key);
    if (command == nullptr)
        return ToolResult::error("Command is unavailable in inspection-only mode");
    if (const std::string error = validate_arguments(command->input_schema, args); !error.empty())
        return ToolResult::error(error);
    if (command->key == "settings_get") {
        const std::string target = args.at("target");
        if (args.contains("slot") && target != "filament")
            return ToolResult::error("slot is only valid for a filament target");
        const auto& keys = setting_keys(target);
        for (const auto& key : args.at("keys"))
            if (std::find(keys.begin(), keys.end(), key.get<std::string>()) == keys.end())
                return ToolResult::error("Setting is unavailable in inspection-only mode");
    }
    std::lock_guard<std::mutex> lock(m_mutex);
    if (m_stopped || m_snapshot.is_null())
        return ToolResult::error("Inspection snapshot is unavailable; no action was performed");
    const auto age = std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - m_captured).count();
    if (age < 0 || age > max_snapshot_age_ms)
        return ToolResult::error("Inspection snapshot is stale; no action was performed", {{"snapshot_age_ms", age}});
    json result;
    if (command->key == "app_state")
        result = m_snapshot.at("app");
    else if (command->key == "plate_list") {
        result = page(m_snapshot.at("plates"), args);
        result["total"] = m_snapshot.at("plate_count");
    } else if (command->key == "preset_list") {
        const std::string type = args.at("type");
        result = page(m_snapshot.at("presets").at(type), args);
        result["total"] = m_snapshot.at("preset_counts").at(type);
    } else {
        const std::string target = args.at("target");
        const json* values = &m_snapshot.at("settings").at(target);
        if (target == "filament") {
            const size_t slot = size_t(args.value("slot", 1));
            if (slot > values->size())
                return ToolResult::error("No such cached filament slot");
            values = &(*values)[slot - 1];
        }
        result = {{"target", target}, {"values", json::object()}};
        for (const auto& key : args.at("keys")) {
            const std::string name = key;
            result["values"][name] = values->contains(name) ? values->at(name) : json();
        }
    }
    result["snapshot_sequence"] = m_sequence;
    result["snapshot_age_ms"] = age;
    result["inspection_only"] = true;
    return ToolResult::ok(std::move(result));
}

}}} // namespace Slic3r::GUI::Mcp
