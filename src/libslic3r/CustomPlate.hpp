#ifndef slic3r_CustomPlate_hpp_
#define slic3r_CustomPlate_hpp_

#include <algorithm>
#include <cmath>
#include <map>
#include <optional>
#include <set>
#include <stdexcept>
#include <string>
#include <vector>

namespace Slic3r {

struct CustomPlateMaterial {
    int first_layer_temperature = 0;
    int temperature = 0;
    double z_adjustment = 0.;
};

struct CustomPlate {
    std::string id;
    std::string name;
    std::map<std::string, CustomPlateMaterial> materials;
};

inline std::string custom_plate_material_type(std::string type)
{
    const auto first = type.find_first_not_of(" \t\r\n");
    const auto last = type.find_last_not_of(" \t\r\n");
    if (first == std::string::npos)
        throw std::invalid_argument("A material type is required.");
    type = type.substr(first, last - first + 1);
    for (char &c : type)
        if (c >= 'a' && c <= 'z') c = char(c - 'a' + 'A');
    return type;
}

std::vector<CustomPlate> parse_custom_plates(const std::string &text);
std::string serialize_custom_plates(const std::vector<CustomPlate> &plates);

inline CustomPlate find_custom_plate(const std::string &profiles, const std::string &id)
{
    auto plates = parse_custom_plates(profiles);
    for (auto &plate : plates)
        if (plate.id == id) return std::move(plate);
    throw std::invalid_argument("The selected custom plate is missing from this printer. Select a plate type again.");
}

inline const CustomPlateMaterial &custom_plate_material(const CustomPlate &plate, const std::string &type)
{
    auto it = plate.materials.find(custom_plate_material_type(type));
    if (it == plate.materials.end())
        throw std::invalid_argument("Custom plate '" + plate.name + "' has no settings for material '" + type + "'.");
    return it->second;
}

inline std::optional<CustomPlate> resolve_custom_plate(bool klipper, const std::string &profiles, const std::string &id)
{
    // Inert for existing files and non-Klipper machines, including stale imported metadata.
    if (!klipper || id.empty()) return std::nullopt;
    return find_custom_plate(profiles, id);
}

inline double custom_plate_z_adjustment(const CustomPlate &plate, const std::vector<std::string> &bed_materials)
{
    if (bed_materials.empty())
        throw std::invalid_argument("Cannot resolve a custom plate Z adjustment without bed-contacting material.");
    std::optional<double> adjustment;
    for (const auto &type : bed_materials) {
        const double value = custom_plate_material(plate, type).z_adjustment;
        if (adjustment && std::abs(*adjustment - value) > 1e-9)
            throw std::invalid_argument("Bed-contacting materials require different custom plate Z adjustments. Print them separately or use matching adjustments.");
        adjustment = value;
    }
    return *adjustment;
}

} // namespace Slic3r
#endif
