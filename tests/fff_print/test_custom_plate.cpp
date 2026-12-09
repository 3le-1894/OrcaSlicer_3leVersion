#include <catch2/catch_all.hpp>
#include "libslic3r/CustomPlate.hpp"
#include "test_helpers.hpp"
using namespace Slic3r;
using namespace Slic3r::Test;

static DynamicPrintConfig custom_plate_export_config()
{
    auto config = multifilament_config(2, {
        {"gcode_flavor", "klipper"}, {"filament_type", "ASA;PLA"},
        {"outer_wall_filament_id", 2}, {"inner_wall_filament_id", 2},
        {"sparse_infill_filament_id", 2}, {"internal_solid_filament_id", 2},
        {"top_surface_filament_id", 2}, {"bottom_surface_filament_id", 2},
        {"enable_prime_tower", 0}, {"skirt_loops", 0}, {"brim_type", "no_brim"},
        {"curr_bed_type", "High Temp Plate"}, {"hot_plate_temp_initial_layer", "105,55"},
        {"hot_plate_temp", "100,50"},
        {"machine_start_gcode", "; selected bed {bed_temperature_initial_layer_single}"}
    });
    config.set_key_value("custom_plate_id", new ConfigOptionString("g10"));
    config.set_key_value("custom_plate_profiles", new ConfigOptionString(serialize_custom_plates({
        {"g10", "G10", {{"PLA", {65, 60, .02}}}}
    })));
    return config;
}

TEST_CASE("Custom plate export ignores an unused filament without a material row", "[CustomPlate][Regression]")
{
    const auto formula = GENERATE(BedTempFormula::btfFirstFilament, BedTempFormula::btfHighestTemp);
    auto config = custom_plate_export_config();
    config.set_key_value("bed_temperature_formula", new ConfigOptionEnum<BedTempFormula>(formula));
    const auto output = slice({cube(5)}, config);
    CHECK(output.find("; CONFIG_BLOCK_START") != std::string::npos);
    CHECK(output.find("; first_layer_bed_temperature = 65") != std::string::npos);
    CHECK(output.find("; selected bed 65") != std::string::npos);
}

TEST_CASE("Built in plate metadata preserves the legacy first slot temperature", "[CustomPlate][Regression]")
{
    auto config = custom_plate_export_config();
    config.set_key_value("custom_plate_id", new ConfigOptionString());
    const auto output = slice({cube(5)}, config);
    CHECK(output.find("; first_layer_bed_temperature = 105") != std::string::npos);
}

TEST_CASE("Custom plate export rejects a missing row when that filament is used", "[CustomPlate][Regression]")
{
    auto config = custom_plate_export_config();
    config.set_key_value("filament_type", new ConfigOptionStrings({"PLA", "ASA"}));
    CHECK_THROWS(slice({cube(5)}, config));
}
