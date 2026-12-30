// Polygon geofence with hysteresis. Pure C++, no Arduino, host-testable.
#pragma once
#include <stdint.h>

struct LatLon {
    double lat, lon; // degrees
};

// Signed distance in metres from point to polygon edge: > 0 inside, < 0 outside.
// Uses a local equirectangular projection around the point: fine for a few-hundred-metre farm.
float polygonSignedDistanceM(const LatLon *poly, uint8_t n, LatLon p);

// Inside/outside state: leaves once more than `exitM` metres outside, returns once more than `enterM` metres inside.
class GeofenceZone
{
  public:
    void setPolygon(const LatLon *poly, uint8_t n) { poly_ = poly; n_ = n; known_ = false; }
    bool valid() const { return poly_ && n_ >= 3; }
    float distanceM(LatLon p) const { return polygonSignedDistanceM(poly_, n_, p); } // needs valid()
    // Feed a good fix; returns current (debounced) inside state.
    bool update(LatLon p, float exitM, float enterM);
    bool inside() const { return inside_; }
    bool known() const { return known_; }

  private:
    const LatLon *poly_ = nullptr;
    uint8_t n_ = 0;
    bool inside_ = false;
    bool known_ = false;
};
