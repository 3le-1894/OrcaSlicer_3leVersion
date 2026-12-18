#pragma once

#include <array>
#include <cmath>
#include <stdexcept>
#include <iomanip>
#include <limits>
#include <locale>
#include <sstream>
#include <string>

namespace Slic3r {

// Keep the bundled Calistar model and its measurement tables in agreement.
// 100x2 means 100 mm wide with two axis positions, not 2 mm tall.
inline constexpr char calistar_model_filename[] = "calistar_100x2.stl";
inline constexpr std::array<double, 2> calistar_axis_nominals{{100., 50.}};
inline constexpr std::array<double, 1> calistar_diagonal_nominals{{100.}};

// Calistar's worksheet uses the ratio of summed measured and nominal lengths.
// Require matched inside/outside readings so a constant contour/flow offset
// cancels, rather than interpreting that offset as material shrinkage.
struct XYShrinkagePair
{
    double nominal = 0.;
    double outside = 0.;
    double inside = 0.;
};

struct XYShrinkageResult
{
    double x_percent;
    double y_percent;
    double xy_percent;
    double axis_difference_bound;
    bool oversized;
};

inline XYShrinkageResult calculate_xy_shrinkage(const std::array<XYShrinkagePair, 3>& x,
                                               const std::array<XYShrinkagePair, 3>& y,
                                               double test_percent, double outside_accuracy, double inside_accuracy)
{
    if (!std::isfinite(test_percent) || test_percent < 50. || test_percent > 150. ||
        !std::isfinite(outside_accuracy) || outside_accuracy <= 0. ||
        !std::isfinite(inside_accuracy) || inside_accuracy <= 0.)
        throw std::invalid_argument("Invalid test shrinkage or caliper accuracy");

    struct Axis { double measured = 0.; double nominal = 0.; int pair_count = 0; };
    const auto sum_axis = [](const auto& pairs) {
        Axis axis;
        for (const auto& pair : pairs) {
            if (pair.nominal == 0. && pair.outside == 0. && pair.inside == 0.)
                continue;
            if (!std::isfinite(pair.nominal) || !std::isfinite(pair.outside) || !std::isfinite(pair.inside) ||
                pair.nominal <= 0. || pair.outside <= 0. || pair.inside <= 0.)
                throw std::invalid_argument("Incomplete or invalid measurement pair");
            axis.measured += pair.outside + pair.inside;
            axis.nominal += 2. * pair.nominal;
            ++axis.pair_count;
        }
        if (axis.pair_count == 0 || !std::isfinite(axis.measured) || !std::isfinite(axis.nominal))
            throw std::invalid_argument("Each axis needs a complete measurement pair");
        return axis;
    };
    const Axis ax = sum_axis(x), ay = sum_axis(y);
    const double combined = test_percent * ((ax.measured + ay.measured) / (ax.nominal + ay.nominal));
    if (!std::isfinite(combined) || combined < 50. || combined > 150.)
        throw std::invalid_argument("Calculated shrinkage is outside the supported range");
    // Each matched pair contributes one outside and one inside error bound.
    // Keep this a worst-case bound: repeated readings do not remove bias.
    const double pair_accuracy = outside_accuracy + inside_accuracy;
    const double x_accuracy = ax.pair_count * pair_accuracy;
    const double y_accuracy = ay.pair_count * pair_accuracy;
    const double bound = test_percent * (x_accuracy / ax.nominal + y_accuracy / ay.nominal);
    if (!std::isfinite(bound))
        throw std::invalid_argument("Caliper accuracy produces an invalid error bound");

    const auto exceeds_accuracy = [](const Axis& axis, double accuracy) {
        // Keep readings exactly at the decimal accuracy limit inside the bound.
        const double rounding_margin = 4. * std::numeric_limits<double>::epsilon() * axis.nominal;
        return axis.measured - axis.nominal > accuracy + rounding_margin;
    };
    return {test_percent * (ax.measured / ax.nominal), test_percent * (ay.measured / ay.nominal), combined,
            bound, exceeds_accuracy(ax, x_accuracy) || exceeds_accuracy(ay, y_accuracy)};
}

struct XYSkewResult
{
    double degrees;
    double factor;
    double ac;
    double bd;
    double ad;
    std::string command;
};

// D runs bottom-left to top-right; d runs top-left to bottom-right.
// Normalize the different Calistar spans before using the parallelogram law,
// matching calculateSkew() in the pinned upstream worksheet. Its axis inputs
// are outside measurements; the paired inside readings remain for shrinkage.
inline XYSkewResult calculate_calistar_xy_skew(const std::array<XYShrinkagePair, 3>& x,
                                               const std::array<XYShrinkagePair, 3>& y,
                                               const std::array<XYShrinkagePair, 2>& diagonals)
{
    const auto axis_ratio = [](const auto& pairs) {
        double measured = 0., nominal = 0.;
        for (const auto& pair : pairs) {
            if (pair.nominal == 0. && pair.outside == 0. && pair.inside == 0.)
                continue;
            if (!std::isfinite(pair.nominal) || !std::isfinite(pair.outside) || pair.nominal <= 0. || pair.outside <= 0.)
                throw std::invalid_argument("Invalid axis measurement");
            measured += pair.outside;
            nominal += pair.nominal;
        }
        const double ratio = measured / nominal;
        if (!std::isfinite(ratio) || ratio < 0.5 || ratio > 1.5)
            throw std::invalid_argument("Missing or implausible axis measurements");
        return ratio;
    };
    const double x_ratio = axis_ratio(x), y_ratio = axis_ratio(y);
    double p_sum = 0., q_sum = 0., nominal = 0.;
    for (const auto& pair : diagonals) {
        if (pair.nominal == 0. && pair.outside == 0. && pair.inside == 0.)
            continue;
        if (!std::isfinite(pair.nominal) || !std::isfinite(pair.outside) || !std::isfinite(pair.inside) ||
            pair.nominal <= 0. || pair.outside <= 0. || pair.inside <= 0.)
            throw std::invalid_argument("Each diagonal position requires both D and d");
        p_sum += pair.outside;
        q_sum += pair.inside;
        nominal += pair.nominal;
    }
    const double p = p_sum / nominal, q = q_sum / nominal;
    if (!std::isfinite(p) || !std::isfinite(q) || p < 0.5 || p > 1.5 || q < 0.5 || q > 1.5)
        throw std::invalid_argument("Missing or implausible diagonal measurements");
    const double cosine = (p * p - q * q) / (2. * x_ratio * y_ratio);
    if (!std::isfinite(cosine) || std::abs(cosine) >= 1.)
        throw std::invalid_argument("Impossible skew geometry");
    const double angle = std::asin(cosine);
    if (std::abs(angle) > 5. * std::acos(-1.) / 180.)
        throw std::invalid_argument("Skew exceeds five degrees; check orientation and mechanics");
    // Equivalent reference lengths, not raw measured Calistar distances.
    // Kalico/Klipper recovers exactly this skew factor from these lengths.
    const double ac = 100. * std::sqrt(1. + cosine);
    const double bd = 100. * std::sqrt(1. - cosine);
    const double ad = 100. / std::sqrt(2.);
    std::ostringstream command;
    command.imbue(std::locale::classic());
    command << std::fixed << std::setprecision(6) << "SET_SKEW XY=" << ac << ',' << bd << ',' << ad;
    return {angle * 180. / std::acos(-1.), std::tan(angle), ac, bd, ad, command.str()};
}

} // namespace Slic3r
