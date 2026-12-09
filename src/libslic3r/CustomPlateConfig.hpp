#ifndef slic3r_CustomPlateConfig_hpp_
#define slic3r_CustomPlateConfig_hpp_
#include "CustomPlate.hpp"
#include "PrintConfig.hpp"
namespace Slic3r {
inline std::optional<CustomPlate> configured_custom_plate(const ConfigBase &config)
{
    const auto *flavor = config.option<ConfigOptionEnum<GCodeFlavor>>("gcode_flavor");
    const auto *id = config.option<ConfigOptionString>("custom_plate_id");
    const auto *profiles = config.option<ConfigOptionString>("custom_plate_profiles");
    return resolve_custom_plate(flavor && flavor->value == gcfKlipper,
                                profiles ? profiles->value : std::string(), id ? id->value : std::string());
}
inline std::string custom_plate_filament_type(const ConfigBase &config, unsigned int filament)
{
    const auto *types = config.option<ConfigOptionStrings>("filament_type");
    if (!types || filament >= types->values.size())
        throw std::invalid_argument("Missing filament material type for the selected custom plate.");
    return types->values[filament];
}
inline int configured_bed_temperature(const ConfigBase &config, unsigned int filament, bool first_layer, BedType bed_type)
{
    if (auto plate = configured_custom_plate(config)) {
        const auto &row = custom_plate_material(*plate, custom_plate_filament_type(config, filament));
        return first_layer ? row.first_layer_temperature : row.temperature;
    }
    const auto *temps = config.option<ConfigOptionInts>(first_layer ? get_bed_temp_1st_layer_key(bed_type) : get_bed_temp_key(bed_type));
    return temps->get_at(filament);
}
inline double configured_custom_z_adjustment(const ConfigBase &config, const std::vector<unsigned int> &bed_filaments)
{
    if (auto plate = configured_custom_plate(config)) {
        std::vector<std::string> materials;
        for (auto id : bed_filaments) materials.push_back(custom_plate_filament_type(config, id));
        return custom_plate_z_adjustment(*plate, materials);
    }
    return 0.;
}
} // namespace Slic3r
#endif
