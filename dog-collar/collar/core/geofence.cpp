#include "geofence.h"
#include <math.h>

static constexpr double M_PER_DEG_LAT = 111320.0;

float polygonSignedDistanceM(const LatLon *poly, uint8_t n, LatLon p)
{
    const double kx = M_PER_DEG_LAT * cos(p.lat * M_PI / 180.0);
    bool inside = false;
    double best = 1e18;
    for (uint8_t i = 0, j = n - 1; i < n; j = i++) {
        // project vertices to metres relative to p (p is the origin)
        double xi = (poly[i].lon - p.lon) * kx, yi = (poly[i].lat - p.lat) * M_PER_DEG_LAT;
        double xj = (poly[j].lon - p.lon) * kx, yj = (poly[j].lat - p.lat) * M_PER_DEG_LAT;
        // ray cast along +x from origin
        if ((yi > 0) != (yj > 0) && 0 < xj + (0 - yj) * (xi - xj) / (yi - yj))
            inside = !inside;
        // distance from origin to segment
        double dx = xi - xj, dy = yi - yj, len2 = dx * dx + dy * dy;
        double t = len2 > 0 ? -(xj * dx + yj * dy) / len2 : 0;
        t = t < 0 ? 0 : (t > 1 ? 1 : t);
        double cx = xj + t * dx, cy = yj + t * dy, d2 = cx * cx + cy * cy;
        if (d2 < best)
            best = d2;
    }
    float d = (float)sqrt(best);
    return inside ? d : -d;
}

bool GeofenceZone::update(LatLon p, float hyst)
{
    if (!valid())
        return inside_;
    float d = polygonSignedDistanceM(poly_, n_, p);
    if (!known_) {
        inside_ = d > 0; // first fix: take the raw side
        known_ = true;
    } else if (inside_ && d < -hyst) {
        inside_ = false;
    } else if (!inside_ && d > hyst) {
        inside_ = true;
    }
    return inside_;
}
