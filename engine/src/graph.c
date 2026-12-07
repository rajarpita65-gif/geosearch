#include "graph.h"
#include "heap.h"

#include <math.h>
#include <stdlib.h>

gs_status graph_init(gs_graph *g, int n)
{
    if (!g) return GS_ERR_NULL;
    g->n = 0; g->head = NULL; g->e = NULL; g->ne = g->cap = 0;
    if (n < 0) return GS_ERR_ARG;
    g->head = malloc((size_t)(n ? n : 1) * sizeof *g->head);
    if (!g->head) return GS_ERR_NOMEM;
    for (int i = 0; i < n; i++) g->head[i] = -1;
    g->n = n;
    return GS_OK;
}

void graph_free(gs_graph *g)
{
    if (!g) return;
    free(g->head); free(g->e);
    g->head = NULL; g->e = NULL; g->n = g->ne = g->cap = 0;
}

static gs_status add_one(gs_graph *g, int u, int v, double w)
{
    if (g->ne == g->cap) {
        int32_t nc = g->cap ? g->cap * 2 : 16;
        gs_edge *ne = realloc(g->e, (size_t)nc * sizeof *ne);
        if (!ne) return GS_ERR_NOMEM;
        g->e = ne; g->cap = nc;
    }
    g->e[g->ne].to = v; g->e[g->ne].w = w; g->e[g->ne].next = g->head[u];
    g->head[u] = g->ne++;
    return GS_OK;
}

gs_status graph_add_edge(gs_graph *g, int u, int v, double w, int bidirectional)
{
    if (!g || !g->head) return GS_ERR_NULL;
    if (u < 0 || v < 0 || u >= g->n || v >= g->n) return GS_ERR_ARG;
    if (!isfinite(w) || w < 0) return GS_ERR_ARG;
    gs_status s = add_one(g, u, v, w);
    if (s == GS_OK && bidirectional) s = add_one(g, v, u, w);
    return s;
}

/* Core search: h == NULL -> Dijkstra. Early exit at dst if dst >= 0. */
static gs_status search(const gs_graph *g, int src, int dst, gs_heuristic h, const void *ctx,
                        double *dist, int32_t *prev, int64_t *visited)
{
    for (int i = 0; i < g->n; i++) { dist[i] = INFINITY; if (prev) prev[i] = -1; }
    gs_heap pq;
    gs_status s = heap_init(&pq, g->ne + 2);          /* lazy deletion: <= E+1 pushes */
    if (s != GS_OK) return s;
    char *done = calloc((size_t)(g->n ? g->n : 1), 1);
    if (!done) { heap_free(&pq); return GS_ERR_NOMEM; }
    int64_t expanded = 0;
    dist[src] = 0.0;
    heap_push(&pq, -(h ? h(ctx, src) : 0.0), src);
    gs_heap_item it;
    while (heap_pop(&pq, &it) == GS_OK) {
        int u = it.idx;
        if (done[u]) continue;
        done[u] = 1; expanded++;
        if (u == dst) break;
        for (int32_t ei = g->head[u]; ei >= 0; ei = g->e[ei].next) {
            int v = g->e[ei].to;
            double nd = dist[u] + g->e[ei].w;
            if (nd < dist[v]) {
                dist[v] = nd; if (prev) prev[v] = u;
                heap_push(&pq, -(nd + (h ? h(ctx, v) : 0.0)), v);
            }
        }
    }
    if (visited) *visited = expanded;
    free(done); heap_free(&pq);
    return GS_OK;
}

gs_status graph_dijkstra(const gs_graph *g, int src, double *dist, int32_t *prev)
{
    if (!g || !g->head || !dist) return GS_ERR_NULL;
    if (src < 0 || src >= g->n) return GS_ERR_ARG;
    return search(g, src, -1, NULL, NULL, dist, prev, NULL);
}

gs_status graph_astar(const gs_graph *g, int src, int dst, gs_heuristic h, const void *ctx,
                      double *dist_out, int32_t *path, int *path_len, int64_t *visited)
{
    if (!g || !g->head || !dist_out || !path || !path_len) return GS_ERR_NULL;
    if (src < 0 || dst < 0 || src >= g->n || dst >= g->n) return GS_ERR_ARG;
    double *dist = malloc((size_t)g->n * sizeof *dist);
    int32_t *prev = malloc((size_t)g->n * sizeof *prev);
    if (!dist || !prev) { free(dist); free(prev); return GS_ERR_NOMEM; }
    gs_status s = search(g, src, dst, h, ctx, dist, prev, visited);
    *path_len = 0; *dist_out = INFINITY;
    if (s == GS_OK && isfinite(dist[dst])) {
        *dist_out = dist[dst];
        int n = 0;
        for (int v = dst; v != -1; v = prev[v]) n++;
        *path_len = n;
        int i = n;
        for (int v = dst; v != -1; v = prev[v]) path[--i] = v;
    }
    free(dist); free(prev);
    return s;
}

gs_status graph_shortest_path(const gs_graph *g, int src, int dst, double *dist_out,
                              int32_t *path, int *path_len, int64_t *visited)
{
    return graph_astar(g, src, dst, NULL, NULL, dist_out, path, path_len, visited);
}
