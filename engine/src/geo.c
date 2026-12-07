#include "geo.h"

#include <math.h>

#define DEG2RAD (3.14159265358979323846 / 180.0)
#define RAD2DEG (180.0 / 3.14159265358979323846)

gs_status geo_to_xyz(double lat, double lon, double xyz[3])
{
    if (!xyz) return GS_ERR_NULL;
    if (!isfinite(lat) || !isfinite(lon) || lat < -90.0 || lat > 90.0 || lon < -180.0 || lon > 180.0)
        return GS_ERR_COORD;
    double la = lat * DEG2RAD, lo = lon * DEG2RAD, cl = cos(la);
    xyz[0] = cl * cos(lo); xyz[1] = cl * sin(lo); xyz[2] = sin(la);
    return GS_OK;
}

double geo_wrap_lon(double lon)
{
    if (!isfinite(lon)) return lon;
    double w = fmod(lon + 180.0, 360.0);
    if (w < 0) w += 360.0;
    return w - 180.0 == -180.0 && lon > 0 ? 180.0 : w - 180.0;   /* keep +180 as +180 */
}

gs_status geo_make_point(gs_point *out, int32_t id, double lat, double lon,
                         float rating, uint8_t cat, uint8_t flags)
{
    if (!out) return GS_ERR_NULL;
    gs_point p = { id, {0, 0, 0}, rating, cat, flags };
    gs_status s = geo_to_xyz(lat, lon, p.x);
    if (s != GS_OK) return s;
    *out = p;
    return GS_OK;
}

void geo_xyz_to_latlon(const double v[3], double *lat, double *lon)
{
    double n = sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
    double z = n > 0 ? v[2] / n : 0.0;
    if (z > 1) z = 1;
    if (z < -1) z = -1;
    if (lat) *lat = asin(z) * RAD2DEG;
    if (lon) *lon = (v[0] == 0.0 && v[1] == 0.0) ? 0.0 : atan2(v[1], v[0]) * RAD2DEG;
}

double geo_haversine_km(double lat1, double lon1, double lat2, double lon2)
{
    double p1 = lat1 * DEG2RAD, p2 = lat2 * DEG2RAD;
    double dp = p2 - p1, dl = (lon2 - lon1) * DEG2RAD;
    double s1 = sin(dp / 2), s2 = sin(dl / 2);
    double a = s1 * s1 + cos(p1) * cos(p2) * s2 * s2;
    if (a > 1) a = 1;
    return 2.0 * GS_EARTH_RADIUS_KM * asin(sqrt(a));
}

double geo_km_to_chord(double km)
{
    double theta = km / GS_EARTH_RADIUS_KM;
    if (theta >= 3.14159265358979323846) return 2.0;
    return 2.0 * sin(theta / 2.0);
}

double geo_chord_to_km(double c)
{
    if (c > 2.0) c = 2.0;
    if (c < 0.0) c = 0.0;
    return 2.0 * GS_EARTH_RADIUS_KM * asin(c / 2.0);
}

double geo_chord2_to_km(double c2) { return geo_chord_to_km(sqrt(c2 < 0 ? 0 : c2)); }
