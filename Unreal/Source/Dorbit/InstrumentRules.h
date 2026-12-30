#pragma once

#include <algorithm>
#include <cmath>

namespace DorbitFlight::Instruments
{
struct Point
{
    double x, y;
    double squared() const { return x * x + y * y; }
    double distance(Point b) const { return (x - b.x) * (x - b.x) + (y - b.y) * (y - b.y); }
};

// The leader starts at the true bearing. Place locks first and never move a
// close lock away from the pilot to make room for a less important contact.
inline Point separate(Point anchor, bool selected, const Point* placed, int count)
{
    const double r = std::sqrt(anchor.squared());
    if (selected && r < 17.) return anchor;
    const auto clearance = [&](Point p)
    {
        double gap = (std::min)(17. * 17., p.squared());
        for (int i = 0; i < count; ++i) gap = (std::min)(gap, p.distance(placed[i]));
        return gap;
    };
    auto best = anchor;
    double space = clearance(best);
    if (space >= 17. * 17.) return best;
    const auto sameSide = [r](double from, double to)
    {
        if (r < 7.) return from * to >= 0.;
        return to >= (std::min)(from * .35, from * 2.) && to <= (std::max)(from * .35, from * 2.);
    };
    // Start with an inward option so two coincident symbols on a cardinal
    // axis at maximum range can separate without crossing that axis.
    const double limit = selected ? 4. : 18.;
    for (double shift : {limit * .5, limit})
        for (int i = 0; i < 16; ++i)
        {
            const double a = i * .392699081698724;
            const double dx = r ? -anchor.x / r : 1., dy = r ? -anchor.y / r : 0.;
            const Point p{anchor.x + shift * (dx * std::cos(a) - dy * std::sin(a)),
                anchor.y + shift * (dy * std::cos(a) + dx * std::sin(a))};
            if (p.squared() > 101. * 101. || !sameSide(anchor.x, p.x) || !sameSide(anchor.y, p.y)) continue;
            const double gap = clearance(p);
            if (gap > space)
            {
                best = p;
                space = gap;
                if (space >= 17. * 17.) return best;
            }
        }
    return best;
}

// Store edited positions as thousandths of available travel. Old layouts
// retain their anchor-relative offsets until the pilot moves the panel.
inline double position(double anchor, double offset, int ratio, double extent, double viewport)
{
    const double travel = (std::max)(0., viewport - extent - 24.);
    return 12. + (ratio < 0 ? std::clamp(anchor + offset - 12., 0., travel) : travel * ratio / 1000.);
}
inline int fraction(double point, double extent, double viewport, bool snap, double zoom = 1.)
{
    const double travel = viewport - extent - 24.;
    if (travel <= 0.) return 0;
    double v = std::clamp(point - 12., 0., travel);
    // The keyboard and stick move in 16-pixel steps in the layout preview.
    // Convert that grid to the instrument's local units before snapping.
    const double step = 16. / zoom;
    if (snap && v < travel - step * .5) v = std::round(v / step) * step;
    return int(std::round(1000. * (std::min)(travel, v) / travel));
}
inline double scale(int percent, double width, double height, double w, double h)
{
    return (std::min)({std::clamp(percent, 80, 300) / 100., w / (width + 24.), h / (height + 24.)});
}
}
