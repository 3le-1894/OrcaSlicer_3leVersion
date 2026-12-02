#pragma once

#include <array>
#include <cmath>
#include <stdexcept>

namespace Slic3r {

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
};

inline XYShrinkageResult calculate_xy_shrinkage(const std::array<XYShrinkagePair, 3>& x,
                                               const std::array<XYShrinkagePair, 3>& y,
                                               double test_percent, double caliper_accuracy)
{
    if (!std::isfinite(test_percent) || test_percent < 50. || test_percent > 150. ||
        !std::isfinite(caliper_accuracy) || caliper_accuracy <= 0.)
        throw std::invalid_argument("Invalid test shrinkage or caliper accuracy");

    struct Axis { double measured = 0.; double nominal = 0.; int count = 0; };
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
            axis.count += 2;
        }
        if (axis.count == 0 || !std::isfinite(axis.measured) || !std::isfinite(axis.nominal))
            throw std::invalid_argument("Each axis needs a complete measurement pair");
        return axis;
    };
    const Axis ax = sum_axis(x), ay = sum_axis(y);
    const double combined = test_percent * ((ax.measured + ay.measured) / (ax.nominal + ay.nominal));
    if (!std::isfinite(combined) || combined < 50. || combined > 150.)
        throw std::invalid_argument("Calculated shrinkage is outside the supported range");
    // A conservative absolute error bound, not a statistical confidence interval.
    return {test_percent * (ax.measured / ax.nominal), test_percent * (ay.measured / ay.nominal), combined,
            test_percent * caliper_accuracy * (ax.count / ax.nominal + ay.count / ay.nominal)};
}

} // namespace Slic3r
