#include "Models.h"

#include <algorithm>
#include <cmath>

namespace aa {

namespace {
// Python round(): ties to even. std::nearbyint uses the current rounding mode, which is
// FE_TONEAREST (ties to even) unless someone changed it.
double pyRound(double v) { return std::nearbyint(v); }
}  // namespace

Box Box::normalized() const {
    Box b = *this;
    const double ax = pyRound(x0), bx = pyRound(x1);
    const double ay = pyRound(y0), by = pyRound(y1);
    b.x0 = std::min(ax, bx);
    b.x1 = std::max(ax, bx);
    b.y0 = std::min(ay, by);
    b.y1 = std::max(ay, by);
    return b;
}

Box Box::padded(int pad, int width, int height) const {
    Box b = normalized();
    b.x0 = std::max(0.0, b.x0 - pad);
    b.y0 = std::max(0.0, b.y0 - pad);
    b.x1 = std::min(double(width), b.x1 + pad);
    b.y1 = std::min(double(height), b.y1 + pad);
    return b;
}

double Box::area() const { return std::max(0.0, x1 - x0) * std::max(0.0, y1 - y0); }

bool Box::overlaps(const Box& o) const {
    return !(x1 <= o.x0 || o.x1 <= x0 || y1 <= o.y0 || o.y1 <= y0);
}

bool Box::containsPoint(double x, double y) const {
    return x0 <= x && x <= x1 && y0 <= y && y <= y1;
}

QRect Box::rect() const {
    const Box n = normalized();
    return QRect(int(n.x0), int(n.y0), int(n.x1 - n.x0), int(n.y1 - n.y0));
}

}  // namespace aa
