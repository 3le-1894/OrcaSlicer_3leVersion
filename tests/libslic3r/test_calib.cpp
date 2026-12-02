#include <catch2/catch_all.hpp>

#include <algorithm>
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
    const auto result = calculate_xy_shrinkage(readings, readings, 100., 0.02);
    CHECK_THAT(result.x_percent, Catch::Matchers::WithinAbs(99., 1e-10));
    CHECK_THAT(result.y_percent, Catch::Matchers::WithinAbs(99., 1e-10));
    CHECK_THAT(result.xy_percent, Catch::Matchers::WithinAbs(99., 1e-10));

    // A verification print at the corrected baseline is nominal: do not compound.
    const std::array<XYShrinkagePair, 3> corrected{{{120., 120.2, 119.8}, {80., 80.2, 79.8}, {40., 40.2, 39.8}}};
    const auto verification = calculate_xy_shrinkage(corrected, corrected, result.xy_percent, 0.02);
    CHECK_THAT(verification.xy_percent, Catch::Matchers::WithinAbs(99., 1e-10));
}

TEST_CASE("XY shrinkage weights valid paired lengths like the Calistar worksheet", "[Calib][XYShrinkage]")
{
    const std::array<XYShrinkagePair, 3> x{{{120., 118.8, 118.8}, {}, {}}};
    const std::array<XYShrinkagePair, 3> y{{{}, {80., 79.6, 79.6}, {}}};
    const auto result = calculate_xy_shrinkage(x, y, 99., 0.02);
    CHECK_THAT(result.x_percent, Catch::Matchers::WithinAbs(98.01, 1e-10));
    CHECK_THAT(result.y_percent, Catch::Matchers::WithinAbs(98.505, 1e-10));
    CHECK_THAT(result.xy_percent, Catch::Matchers::WithinAbs(98.208, 1e-10));
    CHECK(std::abs(result.x_percent - result.y_percent) > result.axis_difference_bound);
}

TEST_CASE("XY shrinkage rejects missing invalid and out of range measurements", "[Calib][XYShrinkage]")
{
    const std::array<XYShrinkagePair, 3> valid{{{120., 120., 120.}, {}, {}}};
    const std::array<XYShrinkagePair, 3> empty{};
    CHECK_THROWS_AS(calculate_xy_shrinkage(empty, valid, 100., 0.02), std::invalid_argument);
    CHECK_THROWS_AS(calculate_xy_shrinkage(valid, empty, 100., 0.02), std::invalid_argument);
    CHECK_THROWS_AS(calculate_xy_shrinkage(valid, valid, 0., 0.02), std::invalid_argument);
    CHECK_THROWS_AS(calculate_xy_shrinkage(valid, valid, 100., 0.), std::invalid_argument);
    auto invalid = valid;
    invalid[0].inside = 0.;
    CHECK_THROWS_AS(calculate_xy_shrinkage(invalid, valid, 100., 0.02), std::invalid_argument);
    invalid[0].inside = std::numeric_limits<double>::quiet_NaN();
    CHECK_THROWS_AS(calculate_xy_shrinkage(invalid, valid, 100., 0.02), std::invalid_argument);
    invalid[0] = {120., 20., 20.};
    CHECK_THROWS_AS(calculate_xy_shrinkage(invalid, invalid, 100., 0.02), std::invalid_argument);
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
