/* gs_types.h - shared types and status codes for the GeoSearch C engine. */
#ifndef GS_TYPES_H
#define GS_TYPES_H

#include <stddef.h>
#include <stdint.h>

/* Coordinates must be finite with |x| <= GS_COORD_LIMIT, so squared distances
 * (<= 3*(2e150)^2) can never overflow to infinity. */
#define GS_COORD_LIMIT 1e150

/* Maximum supported dimensionality. Unused trailing coordinates are 0. */
#define GS_MAXDIM 3

typedef enum {
    GS_OK            =  0,
    GS_ERR_NULL      = -1, /* required pointer was NULL                      */
    GS_ERR_ARG       = -2, /* argument out of range (dim, n, k, NaN key...)  */
    GS_ERR_NOMEM     = -3, /* allocation failed                              */
    GS_ERR_COORD     = -4, /* coordinate is NaN or +/-inf                    */
    GS_ERR_FULL      = -5, /* fixed-capacity container is full               */
    GS_ERR_NOTFOUND  = -6, /* id / point not present                         */
    GS_ERR_CORRUPT   = -7  /* internal invariant violated (validator)        */
} gs_status;

const char *gs_strerror(gs_status s);

/* A stored point: unique id, up to GS_MAXDIM coordinates, and the small
 * attribute set used by filtered queries and ranking. Ids must be unique
 * within one tree and must not equal INT32_MIN. rating must not be NaN. */
typedef struct {
    int32_t id;
    double  x[GS_MAXDIM];
    float   rating;   /* e.g. 0..5                                           */
    uint8_t cat;      /* category code 0..31 (see gs_filter.cat_mask)        */
    uint8_t flags;    /* bit0 = available/open, bit1 = emergency, ...        */
} gs_point;

#define GS_FLAG_OPEN      0x01u
#define GS_FLAG_EMERGENCY 0x02u

#endif /* GS_TYPES_H */
