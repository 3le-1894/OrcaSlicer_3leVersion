#include <catch2/catch_all.hpp>
#include "libslic3r/CustomPlate.hpp"
#include <limits>
#include <nlohmann/json.hpp>
using namespace Slic3r;

static CustomPlate g10()
{
    return {"g10-1", "G10", {{"PLA", {65, 60, .02}}, {"PETG", {80, 75, .02}}, {"ABS", {105, 100, -.01}}}};
}

TEST_CASE("Custom plate material rows survive serialization", "[CustomPlate]")
{
    auto source = std::vector<CustomPlate>{g10(), {"pei-1", "Textured PEI", {{"PLA", {60, 55, 0.}}}}};
    auto copy = parse_custom_plates(serialize_custom_plates(source));
    REQUIRE(copy.size() == 2);
    CHECK(copy[0].id == "g10-1"); CHECK(copy[1].name == "Textured PEI");
    CHECK(custom_plate_material(copy[0], "PLA").first_layer_temperature == 65);
    CHECK(custom_plate_material(copy[0], "PLA").temperature == 60);
    CHECK_THAT(custom_plate_material(copy[0], "PLA").z_adjustment, Catch::Matchers::WithinAbs(.02, 1e-12));
    CHECK(serialize_custom_plates(copy) == serialize_custom_plates(source));
}
TEST_CASE("Renaming and reordering plates retain their identity", "[CustomPlate]")
{
    auto plate = g10(); plate.name = "My G10 & plate";
    auto saved = serialize_custom_plates({{"other", "Other", {}}, plate});
    CHECK(find_custom_plate(saved, "g10-1").name == plate.name);
    CHECK_THROWS(find_custom_plate(saved, "removed"));
}
TEST_CASE("Printers retain separate values for identically named plates", "[CustomPlate]")
{
    auto a = g10(), b = g10(); b.materials["PLA"] = {70, 68, -.03};
    auto first = find_custom_plate(serialize_custom_plates({a}), "g10-1");
    auto second = find_custom_plate(serialize_custom_plates({b}), "g10-1");
    CHECK(custom_plate_material(first, "PLA").temperature == 60);
    CHECK(custom_plate_material(second, "PLA").temperature == 68);
    CHECK_THAT(custom_plate_material(second, "PLA").z_adjustment, Catch::Matchers::WithinAbs(-.03, 1e-12));
}
TEST_CASE("Material lookup shares type values without merging distinct types", "[CustomPlate]")
{
    auto plate = g10();
    CHECK(custom_plate_material(plate, " pla ").first_layer_temperature == 65);
    CHECK(custom_plate_material(plate, "PETG").temperature == 75);
    CHECK_THROWS(custom_plate_material(plate, "PLA-CF"));
    CHECK_THROWS(custom_plate_material(plate, "ASA"));
    CHECK_THROWS(custom_plate_material_type("   "));
}
TEST_CASE("Unused custom settings leave legacy and non Klipper selections inert", "[CustomPlate]")
{
    CHECK_FALSE(resolve_custom_plate(false, "malformed", "selected"));
    CHECK_FALSE(resolve_custom_plate(true, "malformed", ""));
    CHECK(parse_custom_plates("").empty());
    CHECK(serialize_custom_plates({}).empty());
    CHECK(resolve_custom_plate(true, serialize_custom_plates({g10()}), "g10-1").has_value());
    CHECK_THROWS(resolve_custom_plate(true, "", "g10-1"));
}
TEST_CASE("Bed contacting materials must agree on a single print adjustment", "[CustomPlate]")
{
    auto plate = g10();
    CHECK_THAT(custom_plate_z_adjustment(plate, {"PLA", "PETG", "PLA"}), Catch::Matchers::WithinAbs(.02, 1e-12));
    CHECK_THAT(custom_plate_z_adjustment(plate, {"ABS"}), Catch::Matchers::WithinAbs(-.01, 1e-12));
    CHECK_THROWS(custom_plate_z_adjustment(plate, {"PLA", "ABS"}));
    CHECK_THROWS(custom_plate_z_adjustment(plate, {}));
    CHECK_THROWS(custom_plate_z_adjustment(plate, {"missing"}));
    // A later-only ABS support filament is deliberately absent from the contact set.
    CHECK_THAT(custom_plate_z_adjustment(plate, {"PLA"}), Catch::Matchers::WithinAbs(.02, 1e-12));
}
TEST_CASE("Duplicate plate identities names and material rows are rejected", "[CustomPlate]")
{
    CHECK_THROWS(serialize_custom_plates({g10(), g10()}));
    auto other = g10(); other.id = "other"; other.name = " g10 ";
    CHECK_THROWS(serialize_custom_plates({g10(), other}));
    auto json = nlohmann::json::parse(serialize_custom_plates({g10()}));
    json["plates"][0]["materials"].push_back(json["plates"][0]["materials"][0]);
    CHECK_THROWS(parse_custom_plates(json.dump()));
    json["plates"][0]["id"] = "bad id";
    CHECK_THROWS(parse_custom_plates(json.dump()));
}
TEST_CASE("Malformed and unsupported custom plate data is rejected", "[CustomPlate]")
{
    for (const auto &text : {"broken", "[]", "{}", "{\"version\":2,\"plates\":[]}", "{\"version\":4294967297,\"plates\":[]}"}) {
        DYNAMIC_SECTION(text) { CHECK_THROWS(parse_custom_plates(text)); }
    }
    auto data = nlohmann::json::parse(serialize_custom_plates({g10()}));
    data["plates"][0].erase("name"); CHECK_THROWS(parse_custom_plates(data.dump()));
}
TEST_CASE("Temperature values cannot overflow or masquerade as booleans", "[CustomPlate]")
{
    const auto original = nlohmann::json::parse(serialize_custom_plates({g10()}));
    for (auto invalid : {nlohmann::json(-1), nlohmann::json(301), nlohmann::json(4294967296ULL), nlohmann::json(65.5), nlohmann::json(true), nlohmann::json("65"), nlohmann::json(nullptr)}) {
        DYNAMIC_SECTION(invalid.dump()) {
            auto data = original; data["plates"][0]["materials"][0]["first_layer_temperature"] = invalid;
            CHECK_THROWS(parse_custom_plates(data.dump()));
            data = original; data["plates"][0]["materials"][0]["temperature"] = invalid;
            CHECK_THROWS(parse_custom_plates(data.dump()));
        }
    }
}
TEST_CASE("Explicit zero temperature differs from a missing material row", "[CustomPlate]")
{
    auto plate = g10(); plate.materials["PLA"] = {0, 0, 0.};
    auto saved = find_custom_plate(serialize_custom_plates({plate}), plate.id);
    CHECK(custom_plate_material(saved, "PLA").temperature == 0);
    CHECK_THROWS(custom_plate_material(saved, "ASA"));
}
TEST_CASE("Nonfinite Z adjustments cannot be saved", "[CustomPlate]")
{
    auto plate = g10();
    for (double invalid : {std::numeric_limits<double>::quiet_NaN(), std::numeric_limits<double>::infinity(), -std::numeric_limits<double>::infinity()}) {
        DYNAMIC_SECTION(invalid) { plate.materials["PLA"].z_adjustment = invalid; CHECK_THROWS(serialize_custom_plates({plate})); }
    }
}
