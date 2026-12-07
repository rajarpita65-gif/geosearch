/* graph.h - weighted graph (adjacency lists) with Dijkstra and A*.
 * Adjacency lists are stored as singly linked lists threaded through one
 * edge array (head[v] -> edge -> next ...), so adding an edge is O(1).
 * Weights must be finite and >= 0. Shortest paths use the engine's binary
 * heap (keys negated to get a min-heap) with lazy deletion:
 *   Dijkstra O((V + E) log E). */
#ifndef GS_GRAPH_H
#define GS_GRAPH_H

#include "gs_types.h"

typedef struct { int32_t to; double w; int32_t next; } gs_edge;

typedef struct {
    int32_t  n;          /* vertices 0..n-1 */
    int32_t *head;       /* first edge index per vertex, -1 = none */
    gs_edge *e;
    int32_t  ne, cap;
} gs_graph;

gs_status graph_init(gs_graph *g, int n);
void      graph_free(gs_graph *g);                              /* NULL-safe */
gs_status graph_add_edge(gs_graph *g, int u, int v, double w, int bidirectional);

/* Single-source shortest paths. dist[n] (INFINITY if unreachable), prev[n] (-1 = none, may be NULL). */
gs_status graph_dijkstra(const gs_graph *g, int src, double *dist, int32_t *prev);

/* A* from src to dst. h(ctx, v) must be an admissible (never over-estimating)
 * and consistent heuristic. *dist_out = INFINITY if unreachable.
 * path (capacity n) receives src..dst, *path_len its length (0 if unreachable);
 * visited (optional) counts vertices expanded. */
typedef double (*gs_heuristic)(const void *ctx, int v);
gs_status graph_astar(const gs_graph *g, int src, int dst, gs_heuristic h, const void *ctx,
                      double *dist_out, int32_t *path, int *path_len, int64_t *visited);

/* Convenience: Dijkstra as A* with h = 0. */
gs_status graph_shortest_path(const gs_graph *g, int src, int dst, double *dist_out,
                              int32_t *path, int *path_len, int64_t *visited);

#endif
