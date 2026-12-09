#include "CustomPlate.hpp"
#include <nlohmann/json.hpp>
namespace Slic3r {
std::vector<CustomPlate> parse_custom_plates(const std::string &text)
{
    if (text.empty()) return {};
    using nlohmann::json;
    const auto data = json::parse(text);
    if (!data.is_object() || !data.contains("version") || !data["version"].is_number_integer() ||
        data["version"] != 1 || !data.contains("plates") || !data["plates"].is_array())
        throw std::invalid_argument("Unsupported custom plate settings format.");
    std::vector<CustomPlate> plates;
    std::set<std::string> ids, names;
    for (const auto &item : data["plates"]) {
        CustomPlate plate;
        plate.id = item.at("id").get<std::string>();
        plate.name = item.at("name").get<std::string>();
        if (plate.id.empty() || plate.id.find_first_not_of("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789_-") != std::string::npos)
            throw std::invalid_argument("Invalid custom plate identity.");
        if (plate.name.find_first_not_of(" \t\r\n") == std::string::npos || !ids.insert(plate.id).second ||
            !names.insert(custom_plate_material_type(plate.name)).second)
            throw std::invalid_argument("Custom plate names and identities must be unique.");
        const auto &rows = item.at("materials");
        if (!rows.is_array()) throw std::invalid_argument("Invalid custom plate material table.");
        for (const auto &row : rows) {
            const auto type = custom_plate_material_type(row.at("type").get<std::string>());
            if (!row.at("first_layer_temperature").is_number_integer() || !row.at("temperature").is_number_integer() ||
                !row.at("z_adjustment").is_number())
                throw std::invalid_argument("Enter integer bed temperatures and a numeric Z adjustment.");
            const double first = row["first_layer_temperature"].get<double>();
            const double other = row["temperature"].get<double>();
            if (first < 0 || first > 300 || other < 0 || other > 300)
                throw std::invalid_argument("Bed temperatures must be 0 to 300 C.");
            CustomPlateMaterial material { int(first), int(other), row["z_adjustment"].get<double>() };
            if (material.first_layer_temperature < 0 || material.first_layer_temperature > 300 ||
                material.temperature < 0 || material.temperature > 300 || !std::isfinite(material.z_adjustment))
                throw std::invalid_argument("Bed temperatures must be 0 to 300 C and Z adjustments must be finite.");
            if (!plate.materials.emplace(type, material).second)
                throw std::invalid_argument("Each material type may occur only once per plate.");
        }
        plates.push_back(std::move(plate));
    }
    return plates;
}

std::string serialize_custom_plates(const std::vector<CustomPlate> &plates)
{
    if (plates.empty()) return {};
    using nlohmann::json;
    json data = { {"version", 1}, {"plates", json::array()} };
    for (const auto &plate : plates) {
        json rows = json::array();
        for (const auto &[type, row] : plate.materials) {
            if (!std::isfinite(row.z_adjustment)) throw std::invalid_argument("Z adjustment must be finite.");
            rows.push_back({ {"type", type}, {"first_layer_temperature", row.first_layer_temperature},
                             {"temperature", row.temperature}, {"z_adjustment", row.z_adjustment} });
        }
        data["plates"].push_back({ {"id", plate.id}, {"name", plate.name}, {"materials", rows} });
    }
    auto text = data.dump();
    parse_custom_plates(text); // The editor and imported settings use the same validation.
    return text;
}

} // namespace Slic3r
