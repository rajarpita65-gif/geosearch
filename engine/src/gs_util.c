#include "gs_types.h"

const char *gs_strerror(gs_status s)
{
    switch (s) {
    case GS_OK:           return "ok";
    case GS_ERR_NULL:     return "null pointer";
    case GS_ERR_ARG:      return "invalid argument";
    case GS_ERR_NOMEM:    return "out of memory";
    case GS_ERR_COORD:    return "invalid coordinate (NaN/inf)";
    case GS_ERR_FULL:     return "container full";
    case GS_ERR_NOTFOUND: return "not found";
    case GS_ERR_CORRUPT:  return "internal invariant violated";
    }
    return "unknown status";
}
