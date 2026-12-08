#include <catch2/catch_all.hpp>

#include "libslic3r/PrintConfig.hpp"

using namespace Slic3r;

TEST_CASE("Pressure advance migration preserves per-filament enable states", "[Config][Regression]")
{
    DynamicPrintConfig config;
    config.option<ConfigOptionInts>("filament_self_index", true)->values = {1, 1, 2};
    config.option<ConfigOptionBools>("enable_pressure_advance", true)->values = {true, false};
    config.option<ConfigOptionFloats>("pressure_advance", true)->values = {0.021, 0.043};
    normalize_filament_values_to_variants(config);

    const auto* enabled = config.option<ConfigOptionBools>("enable_pressure_advance");
    REQUIRE(enabled->size() == 3);
    CHECK(enabled->get_at(0));
    CHECK(enabled->get_at(1));
    CHECK_FALSE(enabled->get_at(2));
    const auto& values = config.option<ConfigOptionFloats>("pressure_advance")->values;
    REQUIRE(values.size() == 3);
    CHECK_THAT(values[0], Catch::Matchers::WithinAbs(0.021, 1e-9));
    CHECK_THAT(values[1], Catch::Matchers::WithinAbs(0.021, 1e-9));
    CHECK_THAT(values[2], Catch::Matchers::WithinAbs(0.043, 1e-9));

    // A saved per-variant setting is already expanded and must not be overwritten.
    config.option<ConfigOptionFloats>("pressure_advance")->values[1] = 0.037;
    normalize_filament_values_to_variants(config);
    CHECK_THAT(config.option<ConfigOptionFloats>("pressure_advance")->get_at(1), Catch::Matchers::WithinAbs(0.037, 1e-9));
}

// A per-variant filament option read with a single value gives it to every filament variant. A project
// exported by an older CLI holds a single value for an option no loaded preset defined, such as
// filament_ironing_flow.
TEST_CASE("A per-variant filament option read with a single value gives it to every filament variant", "[Config]")
{
    // filament 1 defines Standard and High Flow, filament 2 Standard
    DynamicPrintConfig config;
    config.option<ConfigOptionInts>("filament_self_index", true)->values = {1, 1, 2};
    config.load_from_ini_string("pressure_advance = 0.021", ForwardCompatibilitySubstitutionRule::Disable);
    const auto& values = config.option<ConfigOptionFloats>("pressure_advance")->values;
    REQUIRE(values.size() == 3);
    for (double value : values)
        CHECK_THAT(value, Catch::Matchers::WithinAbs(0.021, 1e-9));
}

namespace {

// A 2-extruder printer whose second extruder holds both a Standard and a High Flow nozzle
// (nozzle_volume_type Hybrid), described by extruder_nozzle_stats. The variant lists carry one
// column per (extruder x volume type) as composed from the presets.
DynamicPrintConfig make_hybrid_printer_config()
{
    DynamicPrintConfig config;
    config.option<ConfigOptionStrings>("extruder_nozzle_stats", true)->values = {"Standard#1", "Standard#3|High Flow#2"};
    config.option<ConfigOptionEnumsGeneric>("extruder_type", true)->values = {etDirectDrive, etDirectDrive};
    config.option<ConfigOptionEnumsGeneric>("nozzle_volume_type", true)->values = {nvtStandard, nvtHybrid};
    config.option<ConfigOptionStrings>("extruder_variant_list", true)->values = {"Direct Drive Standard,Direct Drive High Flow",
                                                                                 "Direct Drive Standard,Direct Drive High Flow"};
    return config;
}

void add_print_variant_columns(DynamicPrintConfig &config)
{
    config.option<ConfigOptionInts>("print_extruder_id", true)->values = {1, 1, 2, 2};
    config.option<ConfigOptionStrings>("print_extruder_variant", true)->values = {"Direct Drive Standard", "Direct Drive High Flow",
                                                                                  "Direct Drive Standard", "Direct Drive High Flow"};
    config.option<ConfigOptionFloats>("outer_wall_speed", true)->values = {30., 200., 50., 500.};
}

} // namespace

TEST_CASE("apply_override fills nil entries from the 0-based default index", "[Config]")
{
    ConfigOptionFloats machine({10., 20., 30.});
    ConfigOptionFloatsNullable filament;
    filament.values = {ConfigOptionFloatsNullable::nil_value(), 42.};

    SECTION("a nil entry picks the slot addressed by its 0-based index") {
        std::vector<int> slot_index{2, 0};
        ConfigOptionFloats resolved(machine);
        REQUIRE(resolved.apply_override(&filament, slot_index));
        REQUIRE(resolved.values == std::vector<double>({30., 42.}));
    }

    SECTION("an index past the machine slots keeps the slot's own value") {
        std::vector<int> slot_index{5, 0};
        ConfigOptionFloats resolved(machine);
        REQUIRE(resolved.apply_override(&filament, slot_index));
        REQUIRE(resolved.values == std::vector<double>({10., 42.}));
    }

    SECTION("a negative index (unresolved slot) keeps the slot's own value") {
        ConfigOptionFloatsNullable all_nil;
        all_nil.values = {ConfigOptionFloatsNullable::nil_value(), ConfigOptionFloatsNullable::nil_value(),
                          ConfigOptionFloatsNullable::nil_value()};
        std::vector<int> slot_index{2, -1, 0};
        ConfigOptionFloats resolved(machine);
        REQUIRE(!resolved.apply_override(&all_nil, slot_index));
        REQUIRE(resolved.values == std::vector<double>({30., 20., 10.}));
    }

    SECTION("all-nil overrides keyed by unresolved slots leave the machine values intact") {
        // The failed-lookup map a degenerate print_extruder_id used to produce; the negative
        // slots must not collapse the machine array to its first value.
        ConfigOptionFloats per_extruder({100., 70., 70., 70., 100.});
        ConfigOptionFloatsNullable all_nil;
        all_nil.values.assign(5, ConfigOptionFloatsNullable::nil_value());
        std::vector<int> slot_index{0, -1, -1, -1, 0};
        ConfigOptionFloats resolved(per_extruder);
        REQUIRE(!resolved.apply_override(&all_nil, slot_index));
        REQUIRE(resolved.values == std::vector<double>({100., 70., 70., 70., 100.}));
    }
}

TEST_CASE("support_different_extruders is true only when the printer defines more than one variant column", "[Config]")
{
    int extruder_count = 0;

    SECTION("a non-Bambu dual-nozzle printer with one variant column reports false") {
        DynamicPrintConfig config;
        config.option<ConfigOptionFloats>("nozzle_diameter", true)->values = {0.4, 0.4};
        // Both extruders resolve to the same default variant, so there is only one column.
        config.option<ConfigOptionStrings>("extruder_variant_list", true)->values = {"Direct Drive Standard",
                                                                                     "Direct Drive Standard"};
        REQUIRE(config.support_different_extruders(extruder_count) == false);
        REQUIRE(extruder_count == 2);
    }

    SECTION("a Bambu H2D-style printer with distinct variants reports true") {
        DynamicPrintConfig config;
        config.option<ConfigOptionFloats>("nozzle_diameter", true)->values = {0.4, 0.4};
        config.option<ConfigOptionStrings>("extruder_variant_list", true)->values = {
            "Direct Drive Standard,Direct Drive High Flow",
            "Direct Drive Standard,Direct Drive High Flow,Direct Drive TPU High Flow"};
        REQUIRE(config.support_different_extruders(extruder_count) == true);
        REQUIRE(extruder_count == 2);
    }

    SECTION("a many-toolhead printer that never opts into variants reports false") {
        // A Snapmaker U1 has four identical toolheads and never defines extruder_variant_list,
        // so the config falls back to a single default variant token.
        DynamicPrintConfig config;
        config.option<ConfigOptionFloats>("nozzle_diameter", true)->values = {0.4, 0.4, 0.4, 0.4};
        REQUIRE(config.support_different_extruders(extruder_count) == false);
        REQUIRE(extruder_count == 4);
    }
}

TEST_CASE("get_config_index_base resolves (volume type, extruder type, id) to a slot", "[Config]")
{
    const std::vector<std::string> variant_list = {"Direct Drive Standard", "Direct Drive High Flow",
                                                   "Direct Drive Standard", "Direct Drive High Flow"};
    const std::vector<int> variant_ids = {1, 1, 2, 2};

    SECTION("a matching (variant, id) pair yields its slot") {
        REQUIRE(get_config_index_base(nvtStandard, etDirectDrive, 1, variant_list, variant_ids) == 0);
        REQUIRE(get_config_index_base(nvtHighFlow, etDirectDrive, 1, variant_list, variant_ids) == 1);
        REQUIRE(get_config_index_base(nvtStandard, etDirectDrive, 2, variant_list, variant_ids) == 2);
        REQUIRE(get_config_index_base(nvtHighFlow, etDirectDrive, 2, variant_list, variant_ids) == 3);
    }

    SECTION("no matching column falls back to slot 0") {
        REQUIRE(get_config_index_base(nvtStandard, etDirectDrive, 3, variant_list, variant_ids) == 0);
        REQUIRE(get_config_index_base(nvtStandard, etBowden, 1, variant_list, variant_ids) == 0);
    }

    SECTION("Hybrid is not a preset variant string and falls back to slot 0") {
        REQUIRE(get_config_index_base(nvtHybrid, etDirectDrive, 2, variant_list, variant_ids) == 0);
    }
}

TEST_CASE("get_extruder_nozzle_volume_count reads the per-extruder volume-type layout", "[Config]")
{
    std::vector<std::vector<NozzleVolumeType>> nozzle_volume_types;

    SECTION("absent stats fall back to one slot per extruder") {
        DynamicPrintConfig config;
        REQUIRE(config.get_extruder_nozzle_volume_count(2, nozzle_volume_types) == 2);
        REQUIRE(nozzle_volume_types.size() == 2);
        REQUIRE(nozzle_volume_types[0].empty());
        REQUIRE(nozzle_volume_types[1].empty());
    }

    SECTION("stats sized differently from the extruder count are ignored") {
        DynamicPrintConfig config;
        config.option<ConfigOptionStrings>("extruder_nozzle_stats", true)->values = {"Standard#1"};
        REQUIRE(config.get_extruder_nozzle_volume_count(2, nozzle_volume_types) == 2);
        REQUIRE(nozzle_volume_types[0].empty());
        REQUIRE(nozzle_volume_types[1].empty());
    }

    SECTION("single volume type per extruder counts one slot each") {
        DynamicPrintConfig config;
        config.option<ConfigOptionStrings>("extruder_nozzle_stats", true)->values = {"Standard#1", "High Flow#1"};
        REQUIRE(config.get_extruder_nozzle_volume_count(2, nozzle_volume_types) == 2);
        REQUIRE(nozzle_volume_types[0] == std::vector<NozzleVolumeType>{nvtStandard});
        REQUIRE(nozzle_volume_types[1] == std::vector<NozzleVolumeType>{nvtHighFlow});
    }

    SECTION("a mixed-nozzle extruder contributes one slot per volume type, ascending enum order") {
        DynamicPrintConfig config;
        // list High Flow first in the token string: parsing must still order Standard before High Flow
        config.option<ConfigOptionStrings>("extruder_nozzle_stats", true)->values = {"Standard#3", "High Flow#3|Standard#3"};
        REQUIRE(config.get_extruder_nozzle_volume_count(2, nozzle_volume_types) == 3);
        REQUIRE(nozzle_volume_types[0] == std::vector<NozzleVolumeType>{nvtStandard});
        REQUIRE(nozzle_volume_types[1] == std::vector<NozzleVolumeType>({nvtStandard, nvtHighFlow}));
    }
}

TEST_CASE("update_values_to_printer_extruders expands one slot per (extruder x volume type)", "[Config]")
{
    SECTION("Hybrid extruder yields three slots, extruder-ascending then volume-ascending") {
        DynamicPrintConfig config = make_hybrid_printer_config();
        add_print_variant_columns(config);

        std::vector<std::vector<NozzleVolumeType>> nozzle_volume_types;
        int extruder_count = 2;
        int count = config.get_extruder_nozzle_volume_count(extruder_count, nozzle_volume_types);
        REQUIRE(count == 3);

        std::vector<int> variant_index = config.update_values_to_printer_extruders(config, extruder_count, count, nozzle_volume_types,
            print_options_with_variant, "print_extruder_id", "print_extruder_variant");

        REQUIRE(variant_index == std::vector<int>({0, 2, 3}));
        REQUIRE(config.option<ConfigOptionFloats>("outer_wall_speed")->values == std::vector<double>({30., 50., 500.}));
        REQUIRE(config.option<ConfigOptionInts>("print_extruder_id")->values == std::vector<int>({1, 2, 2}));
        REQUIRE(config.option<ConfigOptionStrings>("print_extruder_variant")->values ==
                std::vector<std::string>({"Direct Drive Standard", "Direct Drive Standard", "Direct Drive High Flow"}));
    }

    SECTION("stride-2 options keep (normal, silent) pairs together per slot") {
        DynamicPrintConfig config = make_hybrid_printer_config();
        config.option<ConfigOptionInts>("printer_extruder_id", true)->values = {1, 1, 2, 2};
        config.option<ConfigOptionStrings>("printer_extruder_variant", true)->values = {"Direct Drive Standard", "Direct Drive High Flow",
                                                                                        "Direct Drive Standard", "Direct Drive High Flow"};
        config.option<ConfigOptionFloats>("machine_max_speed_x", true)->values = {100., 50., 110., 55., 120., 60., 130., 65.};

        std::vector<std::vector<NozzleVolumeType>> nozzle_volume_types;
        int extruder_count = 2;
        int count = config.get_extruder_nozzle_volume_count(extruder_count, nozzle_volume_types);

        std::vector<int> variant_index = config.update_values_to_printer_extruders(config, extruder_count, count, nozzle_volume_types,
            printer_options_with_variant_2, "printer_extruder_id", "printer_extruder_variant", 2);

        REQUIRE(variant_index == std::vector<int>({0, 2, 3}));
        REQUIRE(config.option<ConfigOptionFloats>("machine_max_speed_x")->values ==
                std::vector<double>({100., 50., 120., 60., 130., 65.}));
    }

    SECTION("single-slot expansion on a Hybrid extruder resolves via the filament volume type") {
        DynamicPrintConfig printer_config = make_hybrid_printer_config();

        DynamicPrintConfig filament_config;
        filament_config.option<ConfigOptionStrings>("filament_extruder_variant", true)->values = {"Direct Drive Standard", "Direct Drive High Flow"};
        filament_config.option<ConfigOptionFloats>("filament_max_volumetric_speed", true)->values = {12., 20.};

        std::vector<std::vector<NozzleVolumeType>> nozzle_volume_types;
        int extruder_count = 2;
        int count = printer_config.get_extruder_nozzle_volume_count(extruder_count, nozzle_volume_types);

        SECTION("default filament volume type selects the Standard column") {
            std::vector<int> variant_index = filament_config.update_values_to_printer_extruders(printer_config, extruder_count, count,
                nozzle_volume_types, filament_options_with_variant, "", "filament_extruder_variant", 1, 2);
            REQUIRE(variant_index == std::vector<int>({0}));
            REQUIRE(filament_config.option<ConfigOptionFloats>("filament_max_volumetric_speed")->values == std::vector<double>({12.}));
        }

        SECTION("a High Flow filament volume type selects the High Flow column") {
            std::vector<int> variant_index = filament_config.update_values_to_printer_extruders(printer_config, extruder_count, count,
                nozzle_volume_types, filament_options_with_variant, "", "filament_extruder_variant", 1, 2, nvtHighFlow);
            REQUIRE(variant_index == std::vector<int>({1}));
            REQUIRE(filament_config.option<ConfigOptionFloats>("filament_max_volumetric_speed")->values == std::vector<double>({20.}));
        }
    }

    SECTION("an extruder without per-type stats does not overrun the slot table when another is Hybrid") {
        DynamicPrintConfig config;
        // e0 carries no per-type stats (empty entry), so the summed volume-type count (2) does
        // not exceed the extruder count even though the Hybrid e1 emits one slot per volume type.
        config.option<ConfigOptionStrings>("extruder_nozzle_stats", true)->values = {"", "Standard#3|High Flow#3"};
        config.option<ConfigOptionEnumsGeneric>("extruder_type", true)->values = {etDirectDrive, etDirectDrive};
        config.option<ConfigOptionEnumsGeneric>("nozzle_volume_type", true)->values = {nvtStandard, nvtHybrid};
        config.option<ConfigOptionStrings>("extruder_variant_list", true)->values = {"Direct Drive Standard,Direct Drive High Flow",
                                                                                     "Direct Drive Standard,Direct Drive High Flow"};
        add_print_variant_columns(config);

        std::vector<std::vector<NozzleVolumeType>> nozzle_volume_types;
        int extruder_count = 2;
        int count = config.get_extruder_nozzle_volume_count(extruder_count, nozzle_volume_types);
        REQUIRE(count == 2);
        REQUIRE(nozzle_volume_types[0].empty());

        std::vector<int> variant_index = config.update_values_to_printer_extruders(config, extruder_count, count, nozzle_volume_types,
            print_options_with_variant, "print_extruder_id", "print_extruder_variant");

        // e0 resolves by its configured type; the Hybrid e1 emits one slot per stats volume type
        REQUIRE(variant_index == std::vector<int>({0, 2, 3}));
        REQUIRE(config.option<ConfigOptionFloats>("outer_wall_speed")->values == std::vector<double>({30., 50., 500.}));
    }

    SECTION("without Hybrid or extra slots the expansion matches the per-extruder resolution") {
        DynamicPrintConfig config;
        config.option<ConfigOptionEnumsGeneric>("extruder_type", true)->values = {etDirectDrive, etDirectDrive};
        config.option<ConfigOptionEnumsGeneric>("nozzle_volume_type", true)->values = {nvtStandard, nvtHighFlow};
        config.option<ConfigOptionStrings>("extruder_variant_list", true)->values = {"Direct Drive Standard,Direct Drive High Flow",
                                                                                     "Direct Drive Standard,Direct Drive High Flow"};
        add_print_variant_columns(config);

        // compute what the per-extruder loop resolves directly, before the arrays are rewritten
        std::vector<int> expected_index;
        for (int e_index = 0; e_index < 2; e_index++)
            expected_index.push_back(config.get_index_for_extruder(e_index + 1, "print_extruder_id", etDirectDrive,
                e_index == 0 ? nvtStandard : nvtHighFlow, "print_extruder_variant"));
        REQUIRE(expected_index == std::vector<int>({0, 3}));

        std::vector<std::vector<NozzleVolumeType>> nozzle_volume_types;
        int extruder_count = 2;
        int count = config.get_extruder_nozzle_volume_count(extruder_count, nozzle_volume_types);
        REQUIRE(count == 2);

        std::vector<int> variant_index = config.update_values_to_printer_extruders(config, extruder_count, count, nozzle_volume_types,
            print_options_with_variant, "print_extruder_id", "print_extruder_variant");

        REQUIRE(variant_index == expected_index);
        REQUIRE(config.option<ConfigOptionFloats>("outer_wall_speed")->values == std::vector<double>({30., 500.}));
    }
}

TEST_CASE("update_values_to_printer_extruders synthesizes degenerate process variant columns", "[Config]")
{
    // Non-BBL process presets and 3mf project configs keep the length-1 defaults for
    // print_extruder_id/print_extruder_variant; only BBL system presets ship full-width columns.
    auto add_degenerate_print_columns = [](DynamicPrintConfig &config) {
        config.option<ConfigOptionInts>("print_extruder_id", true)->values = {1};
        config.option<ConfigOptionStrings>("print_extruder_variant", true)->values = {"Direct Drive Standard"};
        config.option<ConfigOptionFloats>("outer_wall_speed", true)->values = {30.};
    };

    SECTION("a single-column pair on a multi-extruder machine expands to one column per extruder") {
        DynamicPrintConfig config;
        config.option<ConfigOptionEnumsGeneric>("extruder_type", true)->values = {etDirectDrive, etDirectDrive};
        config.option<ConfigOptionEnumsGeneric>("nozzle_volume_type", true)->values = {nvtStandard, nvtStandard};
        config.option<ConfigOptionStrings>("extruder_variant_list", true)->values = {"Direct Drive Standard", "Direct Drive Standard"};
        add_degenerate_print_columns(config);

        std::vector<std::vector<NozzleVolumeType>> nozzle_volume_types;
        int extruder_count = 2;
        int count = config.get_extruder_nozzle_volume_count(extruder_count, nozzle_volume_types);

        std::vector<int> variant_index = config.update_values_to_printer_extruders(config, extruder_count, count, nozzle_volume_types,
            print_options_with_variant, "print_extruder_id", "print_extruder_variant");

        REQUIRE(variant_index == std::vector<int>({0, 1}));
        REQUIRE(config.option<ConfigOptionInts>("print_extruder_id")->values == std::vector<int>({1, 2}));
        REQUIRE(config.option<ConfigOptionStrings>("print_extruder_variant")->values ==
                std::vector<std::string>({"Direct Drive Standard", "Direct Drive Standard"}));
        // width-1 data arrays replicate their only column into every slot
        REQUIRE(config.option<ConfigOptionFloats>("outer_wall_speed")->values == std::vector<double>({30., 30.}));
    }

    SECTION("a multi-variant list synthesizes one column per (extruder x variant)") {
        DynamicPrintConfig config = make_hybrid_printer_config();
        add_degenerate_print_columns(config);

        std::vector<std::vector<NozzleVolumeType>> nozzle_volume_types;
        int extruder_count = 2;
        int count = config.get_extruder_nozzle_volume_count(extruder_count, nozzle_volume_types);
        REQUIRE(count == 3);

        std::vector<int> variant_index = config.update_values_to_printer_extruders(config, extruder_count, count, nozzle_volume_types,
            print_options_with_variant, "print_extruder_id", "print_extruder_variant");

        // same slot resolution as the explicit BBL-style 4-column layout
        REQUIRE(variant_index == std::vector<int>({0, 2, 3}));
        REQUIRE(config.option<ConfigOptionInts>("print_extruder_id")->values == std::vector<int>({1, 2, 2}));
        REQUIRE(config.option<ConfigOptionStrings>("print_extruder_variant")->values ==
                std::vector<std::string>({"Direct Drive Standard", "Direct Drive Standard", "Direct Drive High Flow"}));
        REQUIRE(config.option<ConfigOptionFloats>("outer_wall_speed")->values == std::vector<double>({30., 30., 30.}));
    }

    SECTION("a single-extruder single-column layout is not treated as degenerate") {
        DynamicPrintConfig config;
        config.option<ConfigOptionEnumsGeneric>("extruder_type", true)->values = {etDirectDrive};
        config.option<ConfigOptionEnumsGeneric>("nozzle_volume_type", true)->values = {nvtStandard};
        config.option<ConfigOptionStrings>("extruder_variant_list", true)->values = {"Direct Drive Standard"};
        add_degenerate_print_columns(config);

        std::vector<std::vector<NozzleVolumeType>> nozzle_volume_types;
        int extruder_count = 1;
        int count = config.get_extruder_nozzle_volume_count(extruder_count, nozzle_volume_types);

        config.update_values_to_printer_extruders(config, extruder_count, count, nozzle_volume_types,
            print_options_with_variant, "print_extruder_id", "print_extruder_variant");

        REQUIRE(config.option<ConfigOptionInts>("print_extruder_id")->values == std::vector<int>({1}));
        REQUIRE(config.option<ConfigOptionFloats>("outer_wall_speed")->values == std::vector<double>({30.}));
    }

    SECTION("a second expansion leaves the synthesized layout unchanged") {
        DynamicPrintConfig config;
        config.option<ConfigOptionEnumsGeneric>("extruder_type", true)->values = {etDirectDrive, etDirectDrive};
        config.option<ConfigOptionEnumsGeneric>("nozzle_volume_type", true)->values = {nvtStandard, nvtStandard};
        config.option<ConfigOptionStrings>("extruder_variant_list", true)->values = {"Direct Drive Standard", "Direct Drive Standard"};
        add_degenerate_print_columns(config);

        std::vector<std::vector<NozzleVolumeType>> nozzle_volume_types;
        int extruder_count = 2;
        int count = config.get_extruder_nozzle_volume_count(extruder_count, nozzle_volume_types);

        config.update_values_to_printer_extruders(config, extruder_count, count, nozzle_volume_types,
            print_options_with_variant, "print_extruder_id", "print_extruder_variant");
        DynamicPrintConfig once = config;
        config.update_values_to_printer_extruders(config, extruder_count, count, nozzle_volume_types,
            print_options_with_variant, "print_extruder_id", "print_extruder_variant");

        REQUIRE(config.option<ConfigOptionInts>("print_extruder_id")->values ==
                once.option<ConfigOptionInts>("print_extruder_id")->values);
        REQUIRE(config.option<ConfigOptionStrings>("print_extruder_variant")->values ==
                once.option<ConfigOptionStrings>("print_extruder_variant")->values);
        REQUIRE(config.option<ConfigOptionFloats>("outer_wall_speed")->values ==
                once.option<ConfigOptionFloats>("outer_wall_speed")->values);
    }
}

TEST_CASE("update_values_to_printer_extruders_for_multiple_filaments resolves per-filament slots", "[Config]")
{
    auto make_filament_arrays = [](DynamicPrintConfig &config) {
        config.option<ConfigOptionInts>("filament_self_index", true)->values = {1, 1, 2, 2};
        config.option<ConfigOptionStrings>("filament_extruder_variant", true)->values = {"Direct Drive Standard", "Direct Drive High Flow",
                                                                                         "Direct Drive Standard", "Direct Drive High Flow"};
        config.option<ConfigOptionFloats>("filament_max_volumetric_speed", true)->values = {12., 20., 13., 21.};
    };

    std::set<std::string> filament_keys = filament_options_with_variant;
    filament_keys.insert("filament_self_index");

    SECTION("filament_volume_map picks the concrete volume type on a Hybrid extruder") {
        DynamicPrintConfig config = make_hybrid_printer_config();
        make_filament_arrays(config);
        config.option<ConfigOptionInts>("filament_map", true)->values = {2, 2};
        config.option<ConfigOptionInts>("filament_volume_map", true)->values = {nvtStandard, nvtHighFlow};

        std::vector<std::vector<NozzleVolumeType>> nozzle_volume_types;
        int extruder_count = 2;
        int count = config.get_extruder_nozzle_volume_count(extruder_count, nozzle_volume_types);

        config.update_values_to_printer_extruders_for_multiple_filaments(config, extruder_count, count, filament_keys,
            "filament_self_index", "filament_extruder_variant");

        REQUIRE(config.option<ConfigOptionFloats>("filament_max_volumetric_speed")->values == std::vector<double>({12., 21.}));
        REQUIRE(config.option<ConfigOptionStrings>("filament_extruder_variant")->values ==
                std::vector<std::string>({"Direct Drive Standard", "Direct Drive High Flow"}));
        REQUIRE(config.option<ConfigOptionInts>("filament_self_index")->values == std::vector<int>({1, 2}));
    }

    SECTION("a volume map not sized to the filament count is ignored") {
        DynamicPrintConfig config = make_hybrid_printer_config();
        make_filament_arrays(config);
        config.option<ConfigOptionInts>("filament_map", true)->values = {2, 2};
        // the registered default is a single-element vector; it must not override slot resolution
        config.option<ConfigOptionInts>("filament_volume_map", true)->values = {nvtStandard};

        std::vector<std::vector<NozzleVolumeType>> nozzle_volume_types;
        int extruder_count = 2;
        int count = config.get_extruder_nozzle_volume_count(extruder_count, nozzle_volume_types);

        config.update_values_to_printer_extruders_for_multiple_filaments(config, extruder_count, count, filament_keys,
            "filament_self_index", "filament_extruder_variant");

        // Hybrid resolves as Standard when no usable per-filament map exists
        REQUIRE(config.option<ConfigOptionFloats>("filament_max_volumetric_speed")->values == std::vector<double>({12., 13.}));
        REQUIRE(config.option<ConfigOptionInts>("filament_self_index")->values == std::vector<int>({1, 2}));
    }

    SECTION("a single-filament explicit assignment on a Hybrid extruder is honored") {
        DynamicPrintConfig config = make_hybrid_printer_config();
        config.option<ConfigOptionInts>("filament_self_index", true)->values = {1, 1};
        config.option<ConfigOptionStrings>("filament_extruder_variant", true)->values = {"Direct Drive Standard", "Direct Drive High Flow"};
        config.option<ConfigOptionFloats>("filament_max_volumetric_speed", true)->values = {12., 20.};
        config.option<ConfigOptionInts>("filament_map", true)->values = {2};
        // sized to the (single) filament count: the producers guarantee sizing, so a
        // single-filament map is as trustworthy as any other and the explicit High Flow
        // request must win over the Hybrid->Standard fallback
        config.option<ConfigOptionInts>("filament_volume_map", true)->values = {nvtHighFlow};

        std::vector<std::vector<NozzleVolumeType>> nozzle_volume_types;
        int extruder_count = 2;
        int count = config.get_extruder_nozzle_volume_count(extruder_count, nozzle_volume_types);

        config.update_values_to_printer_extruders_for_multiple_filaments(config, extruder_count, count, filament_keys,
            "filament_self_index", "filament_extruder_variant");

        REQUIRE(config.option<ConfigOptionFloats>("filament_max_volumetric_speed")->values == std::vector<double>({20.}));
        REQUIRE(config.option<ConfigOptionInts>("filament_self_index")->values == std::vector<int>({1}));
    }

    SECTION("without Hybrid or extra slots the volume map is not consulted") {
        DynamicPrintConfig config;
        config.option<ConfigOptionEnumsGeneric>("extruder_type", true)->values = {etDirectDrive, etDirectDrive};
        config.option<ConfigOptionEnumsGeneric>("nozzle_volume_type", true)->values = {nvtStandard, nvtHighFlow};
        config.option<ConfigOptionStrings>("extruder_variant_list", true)->values = {"Direct Drive Standard,Direct Drive High Flow",
                                                                                     "Direct Drive Standard,Direct Drive High Flow"};
        make_filament_arrays(config);
        config.option<ConfigOptionInts>("filament_map", true)->values = {1, 2};
        // sized to the filament count, but inert because no extruder exposes multiple volume types
        config.option<ConfigOptionInts>("filament_volume_map", true)->values = {nvtHighFlow, nvtStandard};

        std::vector<std::vector<NozzleVolumeType>> nozzle_volume_types;
        int extruder_count = 2;
        int count = config.get_extruder_nozzle_volume_count(extruder_count, nozzle_volume_types);
        REQUIRE(count == 2);

        config.update_values_to_printer_extruders_for_multiple_filaments(config, extruder_count, count, filament_keys,
            "filament_self_index", "filament_extruder_variant");

        // filament 1 keeps its extruder's Standard column, filament 2 its extruder's High Flow column
        REQUIRE(config.option<ConfigOptionFloats>("filament_max_volumetric_speed")->values == std::vector<double>({12., 21.}));
        REQUIRE(config.option<ConfigOptionInts>("filament_self_index")->values == std::vector<int>({1, 2}));
    }
}

// update_values_from_multi_to_multi_2 walks the DESTINATION PRINTER's variant list while writing
// into a row taken from the destination PRINT preset, whose arrays are sized to its own
// print_extruder_variant. Those two widths disagree until the print preset is re-selected for the
// new printer -- Tab::load_current_preset() runs this migration first -- so a project authored on
// a single-variant printer, opened and switched to a wider one, wrote past the end of the row.
TEST_CASE("update_values_from_multi_to_multi_2 sizes the destination row to the variant count",
          "[Config][VariantExpansion]")
{
    const std::vector<std::string> src_variants{"Direct Drive Standard"};
    const std::vector<std::string> dst_variants{"Direct Drive Standard", "Direct Drive High Flow",
                                                "Direct Drive Standard", "Direct Drive High Flow"};
    const std::set<std::string>    keys{"outer_wall_speed"};

    // The per-object override as authored on the single-variant printer.
    const auto object_override = [] {
        DynamicPrintConfig c;
        c.option<ConfigOptionFloatsNullable>("outer_wall_speed", true)->values = {42.};
        return c;
    };

    SECTION("a row narrower than the variant list is grown, not overrun") {
        DynamicPrintConfig object_config = object_override();
        DynamicPrintConfig dst;
        dst.option<ConfigOptionFloatsNullable>("outer_wall_speed", true)->values = {200.};

        REQUIRE(object_config.update_values_from_multi_to_multi_2(src_variants, dst_variants, dst, keys) == 0);

        const auto& out = object_config.option<ConfigOptionFloatsNullable>("outer_wall_speed")->values;
        REQUIRE(out.size() == dst_variants.size());
        // Both "Direct Drive Standard" columns match the source variant, so they take the override.
        CHECK(out[0] == Catch::Approx(42.));
        CHECK(out[2] == Catch::Approx(42.));
        // The High Flow columns have no matching source variant: nil, so the destination keeps
        // tracking the print preset rather than being pinned to another variant's value.
        CHECK(std::isnan(out[1]));
        CHECK(std::isnan(out[3]));
    }

    // The regression guard: where the row already matches the variant list -- every case that was
    // not corrupting the heap -- the resize is a no-op and the output is unchanged.
    SECTION("a correctly sized row is untouched") {
        DynamicPrintConfig object_config = object_override();
        DynamicPrintConfig dst;
        dst.option<ConfigOptionFloatsNullable>("outer_wall_speed", true)->values = {200., 500., 210., 510.};

        REQUIRE(object_config.update_values_from_multi_to_multi_2(src_variants, dst_variants, dst, keys) == 0);

        const auto& out = object_config.option<ConfigOptionFloatsNullable>("outer_wall_speed")->values;
        REQUIRE(out.size() == 4);
        CHECK(out[0] == Catch::Approx(42.));    // matched -> override
        CHECK(out[1] == Catch::Approx(500.));   // unmatched -> preset value preserved
        CHECK(out[2] == Catch::Approx(42.));
        CHECK(out[3] == Catch::Approx(510.));
    }

    // is_nil(idx) indexes values[idx] with no bounds check, so a source shorter than its own
    // variant list read out of range before the guard was added.
    SECTION("a source shorter than its variant list is read in range") {
        DynamicPrintConfig object_config = object_override();   // one value...
        DynamicPrintConfig dst;
        dst.option<ConfigOptionFloatsNullable>("outer_wall_speed", true)->values = {200., 500.};

        REQUIRE(object_config.update_values_from_multi_to_multi_2(
            {"Direct Drive Standard", "Direct Drive Standard"},   // ...but two source variants
            {"Direct Drive Standard", "Direct Drive High Flow"}, dst, keys) == 0);

        const auto& out = object_config.option<ConfigOptionFloatsNullable>("outer_wall_speed")->values;
        REQUIRE(out.size() == 2);
        CHECK(out[0] == Catch::Approx(42.));
        CHECK(out[1] == Catch::Approx(500.));
    }

    SECTION("an empty destination variant list is refused") {
        DynamicPrintConfig object_config = object_override();
        DynamicPrintConfig dst;
        dst.option<ConfigOptionFloatsNullable>("outer_wall_speed", true)->values = {200.};

        CHECK(object_config.update_values_from_multi_to_multi_2(src_variants, {}, dst, keys) == -1);
    }
}


TEST_CASE("Legacy sequential Standard columns are completed without changing filament settings", "[Config][FilamentColumns]")
{
    const int count = GENERATE(2, 3);
    DynamicPrintConfig config;
    config.option<ConfigOptionInts>("filament_self_index", true)->values = count == 2 ? std::vector<int>{1, 2} : std::vector<int>{1, 2, 3};
    config.option<ConfigOptionStrings>("filament_extruder_variant", true)->values = std::vector<std::string>(count - 1, "Direct Drive Standard");
    config.option<ConfigOptionFloats>("filament_max_volumetric_speed", true)->values = {20., 2., 5.};
    config.option<ConfigOptionStrings>("filament_settings_id", true)->values = {"custom_a", "custom_b", "custom_c"};
    const DynamicPrintConfig before(config);
    ensure_filament_variant_columns(config, size_t(count));
    CHECK(config.diff(before) == t_config_option_keys{"filament_extruder_variant"});
    CHECK(config.option<ConfigOptionStrings>("filament_extruder_variant")->values == std::vector<std::string>(count, "Direct Drive Standard"));
    const DynamicPrintConfig repaired(config);
    ensure_filament_variant_columns(config, size_t(count));
    CHECK(config.diff(repaired).empty());
}

TEST_CASE("Legacy column repair leaves ambiguous or explicit identity metadata untouched", "[Config][FilamentColumns]")
{
    const int scenario = GENERATE(0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18, 19, 20, 21);
    CAPTURE(scenario);
    DynamicPrintConfig config;
    size_t count = 3;
    config.option<ConfigOptionInts>("filament_self_index", true)->values = {1, 2, 3};
    config.option<ConfigOptionStrings>("filament_extruder_variant", true)->values = {"Direct Drive Standard"};
    if (scenario == 0) config.erase("filament_self_index");
    if (scenario == 1) config.option<ConfigOptionInts>("filament_self_index")->values = {};
    if (scenario == 2) config.option<ConfigOptionInts>("filament_self_index")->values = {1, 2};
    if (scenario == 3) config.option<ConfigOptionInts>("filament_self_index")->values = {1, 1, 2};
    if (scenario == 4) config.option<ConfigOptionInts>("filament_self_index")->values = {1, 0, 3};
    if (scenario == 5) config.option<ConfigOptionInts>("filament_self_index")->values = {1, -2, 3};
    if (scenario == 6) config.option<ConfigOptionInts>("filament_self_index")->values = {2, 1, 3};
    if (scenario == 7) config.option<ConfigOptionInts>("filament_self_index")->values = {1, 2, 4};
    if (scenario == 8) config.option<ConfigOptionInts>("filament_self_index")->values = {1, 1, 2, 3};
    if (scenario == 9) config.erase("filament_extruder_variant");
    if (scenario == 10) config.option<ConfigOptionStrings>("filament_extruder_variant")->values = {};
    if (scenario == 11) config.option<ConfigOptionStrings>("filament_extruder_variant")->values = {""};
    if (scenario == 12) config.option<ConfigOptionStrings>("filament_extruder_variant")->values = {"unknown"};
    if (scenario == 13) config.option<ConfigOptionStrings>("filament_extruder_variant")->values = {"Direct Drive High Flow"};
    if (scenario == 14) config.option<ConfigOptionStrings>("filament_extruder_variant")->values = {"Bowden Standard"};
    if (scenario == 15) config.option<ConfigOptionStrings>("filament_extruder_variant")->values = {"Direct Drive Standard", "Direct Drive High Flow"};
    if (scenario == 16) config.option<ConfigOptionStrings>("filament_extruder_variant")->values = {"Direct Drive Standard", "Bowden Standard"};
    if (scenario == 17) config.option<ConfigOptionStrings>("filament_extruder_variant")->values = {"Direct Drive Standard", "Direct Drive Standard", "Direct Drive Standard"};
    if (scenario == 18) config.option<ConfigOptionStrings>("filament_extruder_variant")->values = std::vector<std::string>(4, "Direct Drive Standard");
    if (scenario == 19) count = 0;
    if (scenario == 20) { count = 1; config.option<ConfigOptionInts>("filament_self_index")->values = {1}; }
    if (scenario == 21) config.option<ConfigOptionInts>("filament_self_index")->values = {1, 2, 3, 4};
    const DynamicPrintConfig before(config);
    ensure_filament_variant_columns(config, count);
    CHECK(config.diff(before).empty());
    CHECK(before.diff(config).empty());
}
