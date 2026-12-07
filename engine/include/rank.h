/* rank.h - multi-attribute ranking on top of exact spatial retrieval.
 *
 * score(p) = ( w_dist * min(1, d/D) + w_rating * (1 - rating/5) + w_avail * [not open] )
 *            / (w_dist + w_rating + w_avail)                  in [0,1], lower = better
 * d = Euclidean distance in the tree's space, D = dist_scale (> 0).
 *
 * VALID LOWER BOUND: the rating and availability terms are >= 0, so any point
 * at distance >= d' has score >= w_dist*min(1,d'/D)/sum - a non-decreasing
 * function of distance. kd_rank_topk exploits this: it fetches the m nearest
 * candidates, scores them, and stops once the k-th best score is <= the bound
 * of every unseen point; otherwise it doubles m. The result is therefore the
 * EXACT top-k by score (not an approximation). With w_dist == 0 no bound
 * exists and all live points are scored.
 * This is a different (and more expensive) query than plain NN/kNN, which
 * rank by distance alone.
 */
#ifndef GS_RANK_H
#define GS_RANK_H

#include "kdtree.h"
#include "query.h"

typedef struct {
    double w_dist, w_rating, w_avail;  /* >= 0, not all 0 */
    double dist_scale;                 /* D > 0, same units as the tree's distances */
} gs_rank_weights;

typedef struct { int32_t id; double dist2; double score; } gs_ranked;

double rank_score(const gs_rank_weights *w, double dist, const gs_point *p);

/* out holds k entries; sorted ascending by (score, id). *fetched (optional)
 * receives the final candidate-set size m (how much retrieval was needed). */
gs_status kd_rank_topk(const gs_kdtree *t, const double *q, int k,
                       const gs_rank_weights *w, const gs_filter *filter,
                       gs_ranked *out, int *n_out, int *fetched);

#endif
