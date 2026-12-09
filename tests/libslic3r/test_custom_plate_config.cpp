#include <catch2/catch_all.hpp>
#include "libslic3r/CustomPlateConfig.hpp"
using namespace Slic3r;

// Exercise the ConfigBase adapter with real dynamic options, without depending on
// a cached FullPrintConfig/Print layout. Full pipeline tests require a fresh core build.
static DynamicConfig plate_config()
{
    DynamicConfig c;
    c.set_key_value("gcode_flavor", new ConfigOptionEnum<GCodeFlavor>(gcfKlipper));
    c.set_key_value("custom_plate_id", new ConfigOptionString("g10"));
    c.set_key_value("custom_plate_profiles", new ConfigOptionString(serialize_custom_plates({
        {"g10", "G10", {{"PLA", {65, 60, .02}}, {"PETG", {80, 75, .02}}, {"ABS", {105, 100, -.01}}}}
    })));
    c.set_key_value("filament_type", new ConfigOptionStrings({"PLA", "PLA", "PETG", "ABS"}));
    c.set_key_value("hot_plate_temp_initial_layer", new ConfigOptionInts({15, 16, 17, 18}));
    c.set_key_value("hot_plate_temp", new ConfigOptionInts({10, 11, 12, 13}));
    return c;
}
TEST_CASE("Dynamic plate options preserve the material table when copied and serialized", "[CustomPlateConfig]")
{
    auto c = plate_config(); DynamicConfig copy(c);
    const auto encoded = c.opt_serialize("custom_plate_profiles");
    auto restored = new ConfigOptionString;
    REQUIRE(restored->deserialize(encoded, false));
    copy.set_key_value("custom_plate_profiles", restored);
    CHECK(copy.opt_serialize("custom_plate_profiles") == encoded);
    CHECK(configured_custom_plate(copy)->id == "g10");
    CHECK(configured_bed_temperature(copy, 0, true, btPEI) == 65);
    CHECK(configured_bed_temperature(copy, 0, false, btPEI) == 60);
}
TEST_CASE("Material type overrides stock temperatures for all matching presets", "[CustomPlateConfig]")
{
    auto c = plate_config();
    for (unsigned id : {0u, 1u}) {
        DYNAMIC_SECTION(id) {
            CHECK(configured_bed_temperature(c, id, true, btPEI) == 65);
            CHECK(configured_bed_temperature(c, id, false, btPEI) == 60);
        }
    }
    CHECK(configured_bed_temperature(c, 2, true, btPEI) == 80);
    CHECK(configured_bed_temperature(c, 2, false, btPEI) == 75);
}
TEST_CASE("Built in and non Klipper choices retain their stock temperature path", "[CustomPlateConfig]")
{
    auto c = plate_config();
    c.set_key_value("gcode_flavor", new ConfigOptionEnum<GCodeFlavor>(gcfMarlinFirmware));
    c.set_key_value("custom_plate_profiles", new ConfigOptionString("invalid"));
    CHECK(configured_bed_temperature(c, 0, true, btPEI) == 15);
    CHECK(configured_bed_temperature(c, 0, false, btPEI) == 10);
    CHECK_THAT(configured_custom_z_adjustment(c, {}), Catch::Matchers::WithinAbs(0., 1e-12));
    c.set_key_value("gcode_flavor", new ConfigOptionEnum<GCodeFlavor>(gcfKlipper));
    c.set_key_value("custom_plate_id", new ConfigOptionString());
    CHECK(configured_bed_temperature(c, 1, true, btPEI) == 16);
    CHECK(configured_bed_temperature(c, 1, false, btPEI) == 11);
}
TEST_CASE("Contact resolution ignores later only material and rejects incompatible contact offsets", "[CustomPlateConfig]")
{
    auto c = plate_config();
    CHECK_THAT(configured_custom_z_adjustment(c, {0, 1, 2}), Catch::Matchers::WithinAbs(.02, 1e-12));
    CHECK_THAT(configured_custom_z_adjustment(c, {0}), Catch::Matchers::WithinAbs(.02, 1e-12));
    CHECK_THROWS(configured_custom_z_adjustment(c, {0, 3}));
    CHECK_THAT(configured_custom_z_adjustment(c, {3}), Catch::Matchers::WithinAbs(-.01, 1e-12));
    CHECK_THROWS(configured_custom_z_adjustment(c, {}));
}
TEST_CASE("Missing selected plate rows and filament identity fail explicitly", "[CustomPlateConfig]")
{
    auto c = plate_config();
    CHECK_THROWS(configured_bed_temperature(c, 4, true, btPEI));
    CHECK_THROWS(configured_custom_z_adjustment(c, {4}));
    c.set_key_value("filament_type", new ConfigOptionStrings({"ASA"}));
    CHECK_THROWS(configured_bed_temperature(c, 0, true, btPEI));
    c.set_key_value("custom_plate_id", new ConfigOptionString("deleted"));
    CHECK_THROWS(configured_bed_temperature(c, 0, false, btPEI));
}
