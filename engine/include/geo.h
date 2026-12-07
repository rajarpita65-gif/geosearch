/* geo.h - geographic <-> unit-sphere conversion.
 *
 * Why: latitude/longitude are angles; treating them as flat x,y distorts
 * distances (a degree of longitude shrinks with cos(lat)) and breaks at the
 * International Date Line (lon +179.9 and -179.9 are neighbours) and at the
 * poles. Instead each (lat, lon) maps to a point on the unit sphere
 *       x = cos(lat)cos(lon), y = cos(lat)sin(lon), z = sin(lat)
 * and a 3-D KD-tree indexes (x,y,z). The straight-line (chord) distance c
 * between two such points and the great-circle angle theta satisfy
 *       c = 2 sin(theta/2)   =>   theta = 2 asin(c/2),
 * a strictly increasing function, so ordering by chord equals ordering by
 * great-circle distance: NN / kNN / radius answers are EXACT. The chord is
 * used for candidate retrieval; haversine on the recovered lat/lon gives the
 * final reported distance in km.
 */
#ifndef GS_GEO_H
#define GS_GEO_H

#include "gs_types.h"

#define GS_EARTH_RADIUS_KM 6371.0088   /* IUGG mean Earth radius */

/* lat in [-90,90], lon in [-180,180] degrees, else GS_ERR_COORD. */
gs_status geo_to_xyz(double lat_deg, double lon_deg, double xyz[3]);
/* Wrap any finite longitude into [-180,180]. */
double    geo_wrap_lon(double lon_deg);
/* Build a ready-to-insert 3-D point from lat/lon (+ attributes). */
gs_status geo_make_point(gs_point *out, int32_t id, double lat_deg, double lon_deg,
                         float rating, uint8_t cat, uint8_t flags);
/* Inverse mapping (xyz need not be exactly unit length). */
void      geo_xyz_to_latlon(const double xyz[3], double *lat_deg, double *lon_deg);

double geo_haversine_km(double lat1, double lon1, double lat2, double lon2);
double geo_km_to_chord(double km);          /* chord on the unit sphere for a surface distance */
double geo_chord_to_km(double chord);
double geo_chord2_to_km(double chord2);     /* from the SQUARED chord the engine returns */

#endif
