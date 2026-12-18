#include <catch2/catch_all.hpp>

#include <algorithm>
#include <cmath>
#include <limits>
#include <sstream>
#include <string>

#include "libslic3r/calib.hpp"
#include "libslic3r/Model.hpp"
#include "libslic3r/TriangleMesh.hpp"
#include "libslic3r/PrintConfig.hpp"
#include "libslic3r/XYShrinkageCalibration.hpp"

using namespace Slic3r;

TEST_CASE("XY shrinkage cancels paired contour offsets and respects the test baseline", "[Calib][XYShrinkage][Regression]")
{
    // One percent physical contraction plus opposite 0.2 mm surface offsets.
    const std::array<XYShrinkagePair, 3> readings{{{120., 119., 118.6}, {80., 79.4, 79.}, {40., 39.8, 39.4}}};
    const auto result = calculate_xy_shrinkage(readings, readings, 100., 0.02, 0.02);
    CHECK_THAT(result.x_percent, Catch::Matchers::WithinAbs(99., 1e-10));
    CHECK_THAT(result.y_percent, Catch::Matchers::WithinAbs(99., 1e-10));
    CHECK_THAT(result.xy_percent, Catch::Matchers::WithinAbs(99., 1e-10));

    // A verification print at the corrected baseline is nominal: do not compound.
    const std::array<XYShrinkagePair, 3> corrected{{{120., 120.2, 119.8}, {80., 80.2, 79.8}, {40., 40.2, 39.8}}};
    const auto verification = calculate_xy_shrinkage(corrected, corrected, result.xy_percent, 0.02, 0.02);
    CHECK_THAT(verification.xy_percent, Catch::Matchers::WithinAbs(99., 1e-10));
}

TEST_CASE("XY shrinkage weights valid paired lengths like the Calistar worksheet", "[Calib][XYShrinkage]")
{
    const std::array<XYShrinkagePair, 3> x{{{120., 118.8, 118.8}, {}, {}}};
    const std::array<XYShrinkagePair, 3> y{{{}, {80., 79.6, 79.6}, {}}};
    const auto result = calculate_xy_shrinkage(x, y, 99., 0.02, 0.02);
    CHECK_THAT(result.x_percent, Catch::Matchers::WithinAbs(98.01, 1e-10));
    CHECK_THAT(result.y_percent, Catch::Matchers::WithinAbs(98.505, 1e-10));
    CHECK_THAT(result.xy_percent, Catch::Matchers::WithinAbs(98.208, 1e-10));
    CHECK(std::abs(result.x_percent - result.y_percent) > result.axis_difference_bound);
}

TEST_CASE("XY shrinkage rejects missing invalid and out of range measurements", "[Calib][XYShrinkage]")
{
    const std::array<XYShrinkagePair, 3> valid{{{120., 120., 120.}, {}, {}}};
    const std::array<XYShrinkagePair, 3> empty{};
    CHECK_THROWS_AS(calculate_xy_shrinkage(empty, valid, 100., 0.02, 0.02), std::invalid_argument);
    CHECK_THROWS_AS(calculate_xy_shrinkage(valid, empty, 100., 0.02, 0.02), std::invalid_argument);
    CHECK_THROWS_AS(calculate_xy_shrinkage(valid, valid, 0., 0.02, 0.02), std::invalid_argument);
    CHECK_THROWS_AS(calculate_xy_shrinkage(valid, valid, 100., 0., 0.02), std::invalid_argument);
    auto invalid = valid;
    invalid[0].inside = 0.;
    CHECK_THROWS_AS(calculate_xy_shrinkage(invalid, valid, 100., 0.02, 0.02), std::invalid_argument);
    invalid[0].inside = std::numeric_limits<double>::quiet_NaN();
    CHECK_THROWS_AS(calculate_xy_shrinkage(invalid, valid, 100., 0.02, 0.02), std::invalid_argument);
    invalid[0] = {120., 20., 20.};
    CHECK_THROWS_AS(calculate_xy_shrinkage(invalid, invalid, 100., 0.02, 0.02), std::invalid_argument);
}

TEST_CASE("XY shrinkage uses both jaw accuracy limits without changing the correction", "[Calib][XYShrinkage][Regression]")
{
    const std::array<XYShrinkagePair, 3> x{{{120., 118.8, 118.8}, {}, {}}};
    const std::array<XYShrinkagePair, 3> y{{{}, {80., 79.2, 79.2}, {}}};
    const auto equal = calculate_xy_shrinkage(x, y, 100., 0.02, 0.02);
    const auto mitutoyo = calculate_xy_shrinkage(x, y, 100., 0.02, 0.04);
    const auto swapped = calculate_xy_shrinkage(x, y, 100., 0.04, 0.02);
    CHECK_THAT(equal.axis_difference_bound, Catch::Matchers::WithinAbs(1. / 24., 1e-10));
    CHECK_THAT(mitutoyo.axis_difference_bound, Catch::Matchers::WithinAbs(0.0625, 1e-10));
    CHECK_THAT(swapped.axis_difference_bound, Catch::Matchers::WithinAbs(mitutoyo.axis_difference_bound, 1e-10));
    CHECK_THAT(mitutoyo.xy_percent, Catch::Matchers::WithinAbs(99., 1e-10));
    CHECK_THAT(mitutoyo.xy_percent, Catch::Matchers::WithinAbs(equal.xy_percent, 1e-10));
    CHECK_THAT(mitutoyo.x_percent, Catch::Matchers::WithinAbs(equal.x_percent, 1e-10));
    CHECK_THAT(mitutoyo.y_percent, Catch::Matchers::WithinAbs(equal.y_percent, 1e-10));
}

TEST_CASE("Vulcan PLA within jaw accuracy does not trigger the Calistar oversized warning", "[Calib][XYShrinkage][Regression]")
{
    constexpr double baseline = 99.73;
    const std::array<XYShrinkagePair, 3> x{{{100., 99.95, 100.}, {50., 50.03, 49.97}, {}}};
    const std::array<XYShrinkagePair, 3> y{{{100., 99.98, 100.02}, {50., 50.03, 50.01}, {}}};
    const auto result = calculate_xy_shrinkage(x, y, baseline, 0.02, 0.04);

    CHECK(result.y_percent > baseline);
    CHECK(std::abs(result.x_percent - result.y_percent) <= result.axis_difference_bound);
    CHECK_FALSE(result.oversized);
    CHECK_THAT(result.xy_percent, Catch::Matchers::WithinAbs(baseline * 599.99 / 600., 1e-10));
}

TEST_CASE("Calistar warns when either axis exceeds its own jaw accuracy bound", "[Calib][XYShrinkage][Regression]")
{
    const std::array<XYShrinkagePair, 3> x{{{100., 100.02, 100.04}, {50., 50.02, 50.04}, {}}};
    const std::array<XYShrinkagePair, 3> y{{{100., 100.02, 100.04}, {}, {}}};
    CHECK_FALSE(calculate_xy_shrinkage(x, y, 99.73, 0.02, 0.04).oversized);

    auto oversized_x = x;
    oversized_x[1].inside += 0.01;
    CHECK(calculate_xy_shrinkage(oversized_x, y, 99.73, 0.02, 0.04).oversized);

    auto oversized_y = y;
    oversized_y[0].inside += 0.01;
    CHECK(calculate_xy_shrinkage(x, oversized_y, 99.73, 0.02, 0.04).oversized);
}

TEST_CASE("XY shrinkage validates each jaw accuracy independently", "[Calib][XYShrinkage]")
{
    const std::array<XYShrinkagePair, 3> valid{{{120., 120., 120.}, {}, {}}};
    const double invalid = GENERATE(0., -0.01, std::numeric_limits<double>::infinity(),
                                    std::numeric_limits<double>::quiet_NaN());
    CHECK_THROWS_AS(calculate_xy_shrinkage(valid, valid, 100., invalid, 0.04), std::invalid_argument);
    CHECK_THROWS_AS(calculate_xy_shrinkage(valid, valid, 100., 0.02, invalid), std::invalid_argument);
}

TEST_CASE("Calistar XY skew preserves diagonal sign and matches firmware geometry", "[Calib][XYSkew][Regression]")
{
    const double degrees = GENERATE(-0.5, 0., 0.5);
    const double scale = GENERATE(0.99, 1.);
    const double sine = std::sin(degrees * std::acos(-1.) / 180.);
    const std::array<XYShrinkagePair, 3> axes{{{120., 120. * scale, 0.}, {80., 80. * scale, 0.}, {}}};
    const std::array<XYShrinkagePair, 2> diagonals{{
        {120., 120. * scale * std::sqrt(1. + sine), 120. * scale * std::sqrt(1. - sine)},
        {80., 80. * scale * std::sqrt(1. + sine), 80. * scale * std::sqrt(1. - sine)}}};
    const auto skew = calculate_calistar_xy_skew(axes, axes, diagonals);
    CHECK_THAT(skew.degrees, Catch::Matchers::WithinAbs(degrees, 1e-10));
    const double side = std::sqrt(2. * skew.ac * skew.ac + 2. * skew.bd * skew.bd - 4. * skew.ad * skew.ad) / 2.;
    const double firmware = std::tan(std::acos(-1.) / 2. - std::acos(
        (skew.ac * skew.ac - side * side - skew.ad * skew.ad) / (2. * side * skew.ad)));
    CHECK_THAT(firmware, Catch::Matchers::WithinAbs(skew.factor, 1e-10));
    auto reversed = diagonals;
    for (auto& pair : reversed)
        std::swap(pair.outside, pair.inside);
    CHECK_THAT(calculate_calistar_xy_skew(axes, axes, reversed).degrees, Catch::Matchers::WithinAbs(-degrees, 1e-10));
    // Verify the actual exported, rounded command, not only full-precision values.
    std::string lengths = skew.command.substr(std::string("SET_SKEW XY=").size());
    std::replace(lengths.begin(), lengths.end(), ',', ' ');
    std::istringstream input(lengths);
    input.imbue(std::locale::classic());
    double ac = 0., bd = 0., ad = 0.;
    REQUIRE(bool(input >> ac >> bd >> ad));
    const double exported_side = std::sqrt(2. * ac * ac + 2. * bd * bd - 4. * ad * ad) / 2.;
    const double exported_factor = std::tan(std::acos(-1.) / 2. - std::acos(
        (ac * ac - exported_side * exported_side - ad * ad) / (2. * exported_side * ad)));
    CHECK_THAT(exported_factor, Catch::Matchers::WithinAbs(skew.factor, 2e-8));
}

TEST_CASE("Calistar XY skew rejects incomplete or impossible measurements", "[Calib][XYSkew]")
{
    const std::array<XYShrinkagePair, 3> axes{{{120., 120., 0.}, {}, {}}};
    const std::array<XYShrinkagePair, 3> empty_axes{};
    const std::array<XYShrinkagePair, 2> diagonals{{{120., 120., 120.}, {}}};
    const std::array<XYShrinkagePair, 2> empty_diagonals{};
    CHECK_THROWS_AS(calculate_calistar_xy_skew(empty_axes, axes, diagonals), std::invalid_argument);
    CHECK_THROWS_AS(calculate_calistar_xy_skew(axes, empty_axes, diagonals), std::invalid_argument);
    CHECK_THROWS_AS(calculate_calistar_xy_skew(axes, axes, empty_diagonals), std::invalid_argument);
    auto invalid = diagonals;
    invalid[0].inside = 0.;
    CHECK_THROWS_AS(calculate_calistar_xy_skew(axes, axes, invalid), std::invalid_argument);
    invalid[0].inside = std::numeric_limits<double>::quiet_NaN();
    CHECK_THROWS_AS(calculate_calistar_xy_skew(axes, axes, invalid), std::invalid_argument);
    invalid[0] = {120., 180., 60.};
    CHECK_THROWS_AS(calculate_calistar_xy_skew(axes, axes, invalid), std::invalid_argument);
}

TEST_CASE("The bundled Calistar model uses two axis positions and one diagonal pair", "[Calib][CalistarModel][Regression]")
{
    CHECK(std::string(calistar_model_filename) == "calistar_100x2.stl");
    REQUIRE(calistar_axis_nominals.size() == 2);
    CHECK_THAT(calistar_axis_nominals[0], Catch::Matchers::WithinAbs(100., 1e-10));
    CHECK_THAT(calistar_axis_nominals[1], Catch::Matchers::WithinAbs(50., 1e-10));
    REQUIRE(calistar_diagonal_nominals.size() == 1);
    CHECK_THAT(calistar_diagonal_nominals[0], Catch::Matchers::WithinAbs(100., 1e-10));
}

TEST_CASE("The two-position Calistar model calibrates shrinkage and signed skew", "[Calib][CalistarModel][Regression]")
{
    // Fixed synthetic measurements represent 1% contraction and opposite
    // 0.2 mm contour offsets on the actual 100 mm and 50 mm contact spans.
    std::array<XYShrinkagePair, 3> readings{{
        {calistar_axis_nominals[0], 99.2, 98.8},
        {calistar_axis_nominals[1], 49.7, 49.3}, {}}};
    const auto shrinkage = calculate_xy_shrinkage(readings, readings, 100., 0.02, 0.04);
    CHECK_THAT(shrinkage.xy_percent, Catch::Matchers::WithinAbs(99., 1e-10));
    readings[0] = {};
    CHECK_THAT(calculate_xy_shrinkage(readings, readings, 100., 0.02, 0.04).xy_percent,
               Catch::Matchers::WithinAbs(99., 1e-10));

    const double degrees = GENERATE(-0.5, 0., 0.5);
    const double sine = std::sin(degrees * std::acos(-1.) / 180.);
    const std::array<XYShrinkagePair, 3> axes{{
        {calistar_axis_nominals[0], 99., 0.},
        {calistar_axis_nominals[1], 49.5, 0.}, {}}};
    const std::array<XYShrinkagePair, 2> diagonals{{
        {calistar_diagonal_nominals[0], 99. * std::sqrt(1. + sine), 99. * std::sqrt(1. - sine)}, {}}};
    CHECK_THAT(calculate_calistar_xy_skew(axes, axes, diagonals).degrees,
               Catch::Matchers::WithinAbs(degrees, 1e-10));
}

namespace {

// The width-resolution getters are protected; expose them so the resolution can be asserted directly.
struct PaPatternProbe : public CalibPressureAdvancePattern
{
    using CalibPressureAdvancePattern::CalibPressureAdvancePattern;
    using CalibPressureAdvancePattern::line_width;
    using CalibPressureAdvancePattern::line_width_first_layer;
};

} // namespace

TEST_CASE("Zero calibration line width resolves to a positive default", "[Calib][Regression]")
{
    DynamicPrintConfig config = DynamicPrintConfig::full_print_config();
    config.set_deserialize_strict({
        {"line_width", "0"},
        {"initial_layer_line_width", "0"},
    });

    Model model;
    model.add_object("cube", "", make_cube(20, 20, 20))->add_instance();

    Calib_Params params;
    params.mode = CalibMode::Calib_PA_Pattern;

    PaPatternProbe pattern(params, config, /* is_bbl_machine */ true, *model.objects.front(), Vec3d(0, 0, 0));

    REQUIRE(pattern.line_width() > 0.);
    REQUIRE(pattern.line_width_first_layer() > 0.);
}

namespace {

struct EndState { double final_e; double max_e; };

EndState simulate_absolute_e(const std::string &gcode)
{
    double final_e = 0.;
    double max_e   = 0.;

    std::istringstream lines(gcode);
    std::string        line;
    while (std::getline(lines, line)) {
        std::istringstream words(line);
        std::string        op;
        if (!(words >> op))
            continue;
        if (op != "G1" && op != "G0" && op != "G92")
            continue;

        std::string word;
        while (words >> word) {
            if (word.size() >= 2 && word[0] == 'E') {
                final_e = std::stod(word.substr(1));
                max_e   = std::max(max_e, final_e);
                break;
            }
        }
    }

    return {final_e, max_e};
}

} // namespace

TEST_CASE("PA pattern resets the extruder after the final layer in absolute E mode", "[Calib][Regression]")
{
    DynamicPrintConfig config = DynamicPrintConfig::full_print_config();
    config.set_deserialize_strict({
        {"use_relative_e_distances", "0"},
        {"line_width", "0.45"},
        {"initial_layer_line_width", "0.45"},
    });

    Model model;
    model.add_object("cube", "", make_cube(20, 20, 20))->add_instance();

    Calib_Params params;
    params.mode  = CalibMode::Calib_PA_Pattern;
    params.start = 0.;
    params.end   = 0.08;
    params.step  = 0.002;

    CalibPressureAdvancePattern pattern(params, config, /* is_bbl_machine */ false, *model.objects.front(), Vec3d(0, 0, 0));
    const CustomGCode::Info     info = pattern.generate_custom_gcodes(config, /* is_bbl_machine */ false, *model.objects.front(),
                                                                      Vec3d(0, 0, 0));

    std::string gcode;
    for (const CustomGCode::Item &item : info.gcodes)
        gcode += item.extra;

    const EndState state = simulate_absolute_e(gcode);

    REQUIRE(state.max_e > 1.);
    REQUIRE_THAT(state.final_e, Catch::Matchers::WithinAbs(0., 1e-9));
}

TEST_CASE("PA pattern custom G-code metadata stays stable between slicing updates", "[Calib][PAPattern][Regression]")
{
    auto config = DynamicPrintConfig::full_print_config();
    config.set_deserialize_strict({{"line_width", "0.45"}, {"initial_layer_line_width", "0.45"}});
    Model model;
    auto* object = model.add_object("PA handle", "", make_cube(20., 20., 20.));
    object->add_instance();
    Calib_Params params;
    params.mode = CalibMode::Calib_PA_Pattern;
    params.start = 0.;
    params.end = 0.08;
    params.step = 0.002;
    CalibPressureAdvancePattern pattern(params, config, false, *object, Vec3d::Zero());
    const auto first = pattern.generate_custom_gcodes(config, false, *object, Vec3d::Zero());
    REQUIRE_FALSE(first.gcodes.empty());
    for (const auto& item : first.gcodes) {
        // Custom blocks do not target a filament. Item equality still compares
        // this field when Print::apply checks whether export must be invalidated.
        CHECK(item.extruder == 0);
        CHECK(item.type == CustomGCode::Custom);
    }
    const auto second = pattern.generate_custom_gcodes(config, false, *object, Vec3d::Zero());
    CHECK(first == second);
}

namespace {

// Filament fed per mm over all extruding moves of a PA pattern printed with `filament_id`, in relative E mode.
double pa_pattern_e_per_mm(const DynamicPrintConfig &config, int filament_id)
{
    Model model;
    ModelObject* object = model.add_object("cube", "", make_cube(20, 20, 20));
    object->add_instance();
    object->config.set("extruder", filament_id + 1);

    Calib_Params params;
    params.mode        = CalibMode::Calib_PA_Pattern;
    params.start       = 0.;
    params.end         = 0.02;
    params.step        = 0.002;
    params.filament_id = filament_id;

    CalibPressureAdvancePattern pattern(params, config, /* is_bbl_machine */ false, *model.objects.front(), Vec3d(0, 0, 0));
    const CustomGCode::Info     info = pattern.generate_custom_gcodes(config, /* is_bbl_machine */ false, *model.objects.front(),
                                                                      Vec3d(0, 0, 0));

    double x = 0., y = 0., e = 0., length = 0.;
    for (const CustomGCode::Item &item : info.gcodes) {
        std::istringstream lines(item.extra);
        std::string        line;
        while (std::getline(lines, line)) {
            std::istringstream words(line);
            std::string        op;
            if (!(words >> op) || (op != "G0" && op != "G1"))
                continue;
            double      nx = x, ny = y, de = 0.;
            std::string word;
            while (words >> word && word[0] != ';') {
                if (word[0] == 'X')
                    nx = std::stod(word.substr(1));
                else if (word[0] == 'Y')
                    ny = std::stod(word.substr(1));
                else if (word[0] == 'E')
                    de = std::stod(word.substr(1));
            }
            const double dist = std::hypot(nx - x, ny - y);
            if (de > 0. && dist > 0.) {
                e += de;
                length += dist;
            }
            x = nx;
            y = ny;
        }
    }
    return length > 0. ? e / length : 0.;
}

} // namespace

TEST_CASE("PA pattern extrudes with the diameter and flow ratio of its test filament", "[Calib]")
{
    DynamicPrintConfig config = DynamicPrintConfig::full_print_config();
    config.set_deserialize_strict({
        {"use_relative_e_distances", "1"},
        {"line_width", "0.45"},
        {"initial_layer_line_width", "0.45"},
        {"filament_diameter", "1.75,2.85"},
        {"filament_flow_ratio", "1,0.9"},
    });

    const double first  = pa_pattern_e_per_mm(config, 0);
    const double second = pa_pattern_e_per_mm(config, 1);
    REQUIRE(first > 0.);
    // Same lines, so the feed scales with the flow ratio over the filament cross-section.
    const double expected = (1.75 * 1.75) / (2.85 * 2.85) * 0.9;
    REQUIRE_THAT(second / first, Catch::Matchers::WithinRel(expected, 0.005));
}
