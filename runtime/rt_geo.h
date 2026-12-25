/* Triangles for the GPU renderer, in batches and on more than one thread (part of rt_gesoft.c).
 *
 * The games draw in very short strips: 11,000 draws of 6 vertices in a frame, nearly all with the state of the one
 * before. Draws that share their state go into one batch, which carries a copy of all the state its vertices need;
 * worker threads turn batches into GPU vertices while the game's thread reads on in the display list, and geo_drain
 * hands the results to rt_gpu_draw in the order of the list. It runs before anything that looks at what was drawn
 * (copies, render to texture, the end of the list), so the picture is the one the direct path gives, vertex for vertex.
 * The memory a list draws from does not change meanwhile: the game waits until the list is done.
 *
 * Only triangles of 3D draws; everything else (sprites, lines, points, 2D) goes the direct way after a drain.
 * RT_GEO=0 turns all of it off, RT_GEO_THREADS=N sets the number of workers. */

typedef struct {
    GpuVertex g;
    float cx, cy, cz, cw, q;
    int x, y;
    uint8_t outside, wneg, zpos, zneg, clip;
} GeoVtx;

typedef struct { const uint8_t *v, *idx; uint32_t count, prim; } GeoPrim;

typedef struct {
    GpuDraw gd;
    XState x;
    VFmt f;
    float world[12], tgen[12], bone[96], shade[2][3];
    uint32_t matcol;
    int cull, gouraud, proj, form;
    float last_uv[2], last_nrm[3];
    uint32_t first, nprims, nverts, n, cap;  /* its draws; vertices read; vertices made, and room for them */
    GpuVertex *out;
    uint64_t tris, xformed;
    int done;
} GeoBatch;

#define GEO_BATCHES 4096    /* a power of two */
#define GEO_AT(n) (&geo.b[(n) & (GEO_BATCHES - 1)])
#define GEO_PRIMS 65536
#define GEO_VERTS (1u << 20)
#define GEO_CLOSE 384       /* vertices after which a batch is given to the workers */
#define GEO_WORKERS 3

static struct {
    int on;                 /* 0 not decided, 1 yes, -1 no */
    int workers, open, serial, need_nrm;
    uint64_t nrm_batch;     /* 1 + the last batch with normals, and its last draw with them */
    uint32_t nrm_prim;
    uint32_t pitches[4];    /* of the framebuffers the batches waiting draw to */
    int npitches, vram_verts;
    GeoBatch *b;
    GeoPrim *prims;
    GpuVertex *verts;
    uint32_t np, nv;
    uint32_t clut, matrices;
    GeoVtx *tmp[GEO_WORKERS + 1];
    /* batches since the start, never set back: a worker that was held up cannot mistake a new batch for the one it saw */
    uint64_t nb, drained, published, taken;
    uint64_t batches, drains;
} geo;

/* --- one vertex --- (the arithmetic of decode_vertex and transform_vertex, without 2D and morphing) */
HOT_INLINE void geo_vertex(GeoBatch *b, const uint8_t *p, GeoVtx *o, int tc, int col, int nf, int pf, int wt) {
    const XState *x = &b->x;
    const VFmt *f = &b->f;
    float pos[3], nrm[3] = { 0, 0, 0 }, uv[2];
    int c0[4], c1[3] = { 0, 0, 0 };
    uint32_t c = col >= 4 ? read_color(col, p + f->coloff) : b->matcol;
    for (int i = 0; i < 4; i++) c0[i] = (int)((c >> (8 * i)) & 0xFF);
    if (nf) {
        const uint8_t *n = p + f->nrmoff;
        if (nf == 1) for (int i = 0; i < 3; i++) nrm[i] = (float)(int8_t)n[i] * (1.0f / 128.0f);
        else if (nf == 2) for (int i = 0; i < 3; i++) nrm[i] = (float)(int16_t)rd16(n + 2 * i) * (1.0f / 32768.0f);
        else for (int i = 0; i < 3; i++) nrm[i] = rdf(n + 4 * i);
    }
    const uint8_t *ps = p + f->posoff;
    if (pf == 3) for (int i = 0; i < 3; i++) pos[i] = rdf(ps + 4 * i);
    else if (pf == 2) for (int i = 0; i < 3; i++) pos[i] = (int16_t)rd16(ps + 2 * i) / 32768.0f;
    else for (int i = 0; i < 3; i++) pos[i] = (int8_t)ps[i] / 128.0f;
    if (wt) {
        float skin[12] = { 0 }, t[3];
        for (int j = 0; j < f->nw; j++) {
            float w = wt == 1 ? p[j] / 128.0f : wt == 2 ? rd16(p + 2 * j) / 32768.0f : rdf(p + 4 * j);
            const float *m = b->bone + j * 12;
            if (w != 0.0f) for (int i = 0; i < 12; i++) skin[i] += w * m[i];
        }
        v3_m43(t, pos, skin); memcpy(pos, t, sizeof(t));
        n3_m43(t, nrm, skin); memcpy(nrm, t, sizeof(t));
    }
    if (x->readuv) {
        const uint8_t *t = p + f->tcoff;
        if (tc == 1) { uv[0] = t[0] * (1.0f / 128.0f); uv[1] = t[1] * (1.0f / 128.0f); }
        else if (tc == 2) { uv[0] = rd16(t) * (1.0f / 32768.0f); uv[1] = rd16(t + 2) * (1.0f / 32768.0f); }
        else { uv[0] = rdf(t); uv[1] = rdf(t + 4); }
        if (x->uvgen == 0) { uv[0] = uv[0] * x->uscale + x->uoff; uv[1] = uv[1] * x->vscale + x->voff; }
        b->last_uv[0] = uv[0]; b->last_uv[1] = uv[1];
    } else {
        uv[0] = b->last_uv[0]; uv[1] = b->last_uv[1];
    }
    if (nf) memcpy(b->last_nrm, nrm, sizeof(nrm));
    else memcpy(nrm, b->last_nrm, sizeof(nrm));
    if (x->negnrm) { nrm[0] = -nrm[0]; nrm[1] = -nrm[1]; nrm[2] = -nrm[2]; }

    float wp[3] = { 0, 0, 0 }, clip[4], wn[3] = { 0, 0, 1 };
    if (x->world_to_clip) { v3_m43(wp, pos, b->world); v3_m44(clip, wp, x->m); }
    else v3_m44(clip, pos, x->m);
    Vtx pr;
    pr.cx = clip[0]; pr.cy = clip[1]; pr.cz = clip[2]; pr.cw = clip[3];
    if (project(x, &pr, 0)) { o->outside = 1; return; }
    o->outside = 0;
    o->cx = clip[0]; o->cy = clip[1]; o->cz = clip[2]; o->cw = clip[3];
    o->x = pr.x; o->y = pr.y;
    int zp = 0, zn = 0;
    outside_z(&pr, &zp, &zn);
    o->zpos = (uint8_t)zp; o->zneg = (uint8_t)zn;
    o->wneg = clip[3] < 0;
    o->clip = clip[2] < -clip[3];
    if (x->needs_normal) { n3_m43(wn, nrm, b->world); normalize_or_001(wn); }
    float q = 0.0f;
    if (x->uvgen == 1) {
        float src[3], stq[3];
        switch (x->projmode) {
        case 0: memcpy(src, pos, sizeof(src)); break;
        case 1: src[0] = uv[0]; src[1] = uv[1]; src[2] = 0.0f; break;
        case 2: { float len = sqrtf(dot3(nrm, nrm)); for (int i = 0; i < 3; i++) src[i] = len > 0 ? nrm[i] / len : nrm[i]; break; }
        default: memcpy(src, nrm, sizeof(src)); break;
        }
        v3_m43(stq, src, b->tgen);
        uv[0] = stq[0]; uv[1] = stq[1]; q = stq[2];
    } else if (x->uvgen == 2) {
        uv[0] = (dot3(b->shade[0], wn) + 1.0f) / 2.0f;
        uv[1] = (dot3(b->shade[1], wn) + 1.0f) / 2.0f;
    }
    if (x->light) do_lighting(x, c0, c1, wp, wn);
    o->q = q;
    o->g.x = (pr.x + 1) / 16.0f;
    o->g.y = (pr.y + 1) / 16.0f;
    o->g.z = (float)pr.z;
    o->g.w = clip[3];
    o->g.s = uv[0]; o->g.t = uv[1];
    o->g.q = b->proj ? q : 1.0f;
    for (int i = 0; i < 4; i++) o->g.c0[i] = (uint8_t)c0[i];
    for (int i = 0; i < 3; i++) o->g.c1[i] = (uint8_t)c1[i];
    o->g.c1[3] = 0;
    o->g.fog = x->fog ? x->posfog[0] * pos[0] + x->posfog[1] * pos[1] + x->posfog[2] * pos[2] + x->posfog[3] : 1.0f;
}

/* the formats that make up nearly all of both games' vertices, compiled for themselves */
#define GEO_FORM(tc, col, nrm, pos, wt) ((tc) | (col) << 2 | (nrm) << 5 | (pos) << 7 | (wt) << 9)
#define GEO_RUN(tc, col, nrm, pos, wt) for (uint32_t i = 0; i < n; i++, p += b->f.size) geo_vertex(b, p, &o[i], tc, col, nrm, pos, wt)
static void geo_vertices(GeoBatch *b, const uint8_t *p, uint32_t n, GeoVtx *o) {
    switch (b->form) {
    case GEO_FORM(2, 7, 1, 3, 0): GEO_RUN(2, 7, 1, 3, 0); break;
    case GEO_FORM(2, 7, 1, 3, 3): GEO_RUN(2, 7, 1, 3, 3); break;
    case GEO_FORM(1, 6, 1, 3, 0): GEO_RUN(1, 6, 1, 3, 0); break;
    case GEO_FORM(1, 6, 1, 3, 3): GEO_RUN(1, 6, 1, 3, 3); break;
    default: GEO_RUN(b->f.tc, b->f.col, b->f.nrm, b->f.pos, b->f.wt); break;
    }
}

/* --- triangles --- */
static void geo_emit(GeoBatch *b, const Vtx *v) {
    GpuVertex *o = &b->out[b->n++];
    o->x = (v->x + 1) / 16.0f;
    o->y = (v->y + 1) / 16.0f;
    o->z = (float)v->z;
    o->w = v->cw;
    o->s = v->s; o->t = v->t;
    o->q = b->proj ? v->q : 1.0f;
    for (int i = 0; i < 4; i++) o->c0[i] = (uint8_t)iclamp(v->c0[i], 0, 255);
    for (int i = 0; i < 3; i++) o->c1[i] = (uint8_t)iclamp(v->c1[i], 0, 255);
    o->c1[3] = 0;
    o->fog = v->fog;
}

/* clipped against the near plane, as submit_tri does */
static void geo_clipped(GeoBatch *b, const GeoVtx *const in[3], const GeoVtx *prov) {
    Vtx t[3], out[8];
    for (int i = 0; i < 3; i++) {
        const GeoVtx *v = in[b->cull == CULL_CW ? 2 - i : i], *c = b->gouraud ? v : prov;
        t[i].cx = v->cx; t[i].cy = v->cy; t[i].cz = v->cz; t[i].cw = v->cw;
        t[i].x = v->x; t[i].y = v->y; t[i].z = (int)v->g.z;
        t[i].s = v->g.s; t[i].t = v->g.t; t[i].q = v->q; t[i].fog = v->g.fog;
        for (int k = 0; k < 4; k++) t[i].c0[k] = c->g.c0[k];
        for (int k = 0; k < 3; k++) t[i].c1[k] = c->g.c1[k];
        t[i].outside = 0;
    }
    int m = 0;
    for (int i = 0; i < 3; i++) {
        const Vtx *p = &t[i], *q = &t[(i + 1) % 3];
        float dp = p->cz + p->cw, dq = q->cz + q->cw;
        if (dp >= 0) out[m++] = *p;
        if ((dp <= 0 && dq > 0) || (dp > 0 && dq <= 0)) {
            if (dq < 0) lerp_vtx(&b->x, &out[m++], dp / (dp - dq), p, q);
            else lerp_vtx(&b->x, &out[m++], dq / (dq - dp), q, p);
        }
    }
    for (int i = 2; i < m; i++) {
        const Vtx *v[3] = { &out[0], &out[i - 1], &out[i] };
        if (v[0]->outside || v[1]->outside || v[2]->outside) continue;
        int64_t ar = area2(v[0], v[1], v[2]);
        if (ar < 0 ? b->cull != CULL_OFF : ar == 0) continue;
        b->tris++;
        for (int k = 0; k < 3; k++) geo_emit(b, v[k]);
    }
}

HOT_INLINE void geo_tri(GeoBatch *b, const GeoVtx *v0, const GeoVtx *v1, const GeoVtx *v2, const GeoVtx *prov) {
    if (v0->outside | v1->outside | v2->outside) return;
    if (v0->wneg & v1->wneg & v2->wneg) return;
    int pos = v0->zpos + v1->zpos + v2->zpos, neg = v0->zneg + v1->zneg + v2->zneg;
    if (pos + neg > 0 && (!b->x.clamp || pos >= 3 || neg >= 3)) return;
    if (v0->clip | v1->clip | v2->clip) { const GeoVtx *v[3] = { v0, v1, v2 }; geo_clipped(b, v, prov); return; }
    if (b->cull == CULL_CW) { const GeoVtx *s = v0; v0 = v2; v2 = s; }
    int64_t ar = (int64_t)(v1->x - v0->x) * (v2->y - v0->y) - (int64_t)(v2->x - v0->x) * (v1->y - v0->y);
    if (ar < 0 ? b->cull != CULL_OFF : ar == 0) return;
    b->tris++;
    GpuVertex *o = &b->out[b->n];
    b->n += 3;
    o[0] = v0->g; o[1] = v1->g; o[2] = v2->g;
    if (!b->gouraud)
        for (int i = 0; i < 3; i++) { memcpy(o[i].c0, prov->g.c0, 4); memcpy(o[i].c1, prov->g.c1, 4); }
}

static void geo_process(GeoBatch *b, int who) {
    for (uint32_t k = 0; k < b->nprims; k++) {
        const GeoPrim *p = &geo.prims[b->first + k];
        uint32_t count = p->count, lo = 0, hi = count - 1;
        GeoVtx *v = geo.tmp[who];
        if (p->idx) {
            lo = 0xFFFFFFFFu; hi = 0;
            for (uint32_t i = 0; i < count; i++) {
                uint32_t ix = b->f.idx == 1 ? p->idx[i] : b->f.idx == 2 ? rd16(p->idx + 2 * i) : rd32(p->idx + 4 * i);
                if (ix < lo) lo = ix;
                if (ix > hi) hi = ix;
            }
            if (hi - lo > 65535) continue;
        }
        geo_vertices(b, p->v + (size_t)lo * b->f.size, hi - lo + 1, v);
        b->xformed += hi - lo + 1;
#define IX(i) (p->idx ? (b->f.idx == 1 ? p->idx[i] : b->f.idx == 2 ? rd16(p->idx + 2 * (i)) : rd32(p->idx + 4 * (i))) - lo : (i))
#define V(i) (&v[IX(i)])
        if (p->prim == 3) for (uint32_t i = 0; i + 2 < count; i += 3) geo_tri(b, V(i), V(i + 1), V(i + 2), V(i + 2));
        else if (p->prim == 5) for (uint32_t i = 2; i < count; i++) geo_tri(b, V(0), V(i - 1), V(i), V(i));
        else for (uint32_t i = 0; i + 2 < count; i++) {
            if (i & 1) geo_tri(b, V(i + 1), V(i), V(i + 2), V(i + 2));
            else geo_tri(b, V(i), V(i + 1), V(i + 2), V(i + 2));
        }
#undef V
#undef IX
    }
}

/* --- workers --- */
#ifndef _WIN32
static pthread_mutex_t g_geo_lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t g_geo_cv = PTHREAD_COND_INITIALIZER;
static pthread_cond_t g_geo_cv_slow = PTHREAD_COND_INITIALIZER;
static int g_geo_asleep, g_geo_asleep_slow, g_geo_fast = 99;  /* workers after g_geo_fast run on small cores */
#define GEO_DEEP 16  /* they take a batch only when so many wait: they need three times as long, and geo_drain waits for the last */
static int geo_enough(int who) {
    return __atomic_load_n(&geo.published, __ATOMIC_SEQ_CST) >= __atomic_load_n(&geo.taken, __ATOMIC_SEQ_CST) + (who > g_geo_fast ? GEO_DEEP : 1);
}

static int geo_take(int who) {
    uint64_t t = __atomic_load_n(&geo.taken, __ATOMIC_ACQUIRE);
    while (t < __atomic_load_n(&geo.published, __ATOMIC_ACQUIRE))
        if (__atomic_compare_exchange_n(&geo.taken, &t, t + 1, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
            geo_process(GEO_AT(t), who);
            __atomic_store_n(&GEO_AT(t)->done, 1, __ATOMIC_RELEASE);
            return 1;
        }
    return 0;
}

static inline void geo_relax(void) {
#if defined(__aarch64__)
    __asm__ volatile("yield");
#elif defined(__x86_64__)
    __asm__ volatile("pause");
#endif
}

static void *geo_worker(void *arg) {
    int who = (int)(intptr_t)arg, idle = 0;
#ifdef __ANDROID__
    pthread_setname_np(pthread_self(), "gow vertices");
#endif
    for (;;) {
        int slow = who > g_geo_fast;
        if ((!slow || geo_enough(who)) && geo_take(who)) { idle = 0; continue; }
        if (++idle < 3000 && !slow) { geo_relax(); continue; }  /* the next batch is usually microseconds away */
        idle = 0;
        pthread_mutex_lock(&g_geo_lock);
        int *asleep = slow ? &g_geo_asleep_slow : &g_geo_asleep;
        __atomic_add_fetch(asleep, 1, __ATOMIC_SEQ_CST);
        while (!geo_enough(who)) pthread_cond_wait(slow ? &g_geo_cv_slow : &g_geo_cv, &g_geo_lock);
        __atomic_sub_fetch(asleep, 1, __ATOMIC_SEQ_CST);
        pthread_mutex_unlock(&g_geo_lock);
    }
    return NULL;
}

static void geo_publish(void) {
    __atomic_store_n(&geo.published, geo.nb, __ATOMIC_SEQ_CST);
    if (!geo.workers) return;
    int fast = __atomic_load_n(&g_geo_asleep, __ATOMIC_SEQ_CST), slow = __atomic_load_n(&g_geo_asleep_slow, __ATOMIC_SEQ_CST) && geo_enough(g_geo_fast + 1);
    if (!fast && !slow) return;
    pthread_mutex_lock(&g_geo_lock);
    if (fast) pthread_cond_broadcast(&g_geo_cv);
    if (slow) pthread_cond_broadcast(&g_geo_cv_slow);
    pthread_mutex_unlock(&g_geo_lock);
}
static int geo_done(const GeoBatch *b) { return __atomic_load_n(&b->done, __ATOMIC_ACQUIRE); }
#else  /* batches only */
static int geo_take(int who) {
    if (geo.taken >= geo.published) return 0;
    geo_process(GEO_AT(geo.taken), who);
    GEO_AT(geo.taken++)->done = 1;
    return 1;
}
static void geo_relax(void) {}
static void geo_publish(void) { geo.published = geo.nb; }
static int geo_done(const GeoBatch *b) { return b->done; }
#endif

static int geo_start(void) {
    const char *e = getenv("RT_GEO");
    geo.on = -1;
    if (e && !atoi(e)) return 0;
    geo.b = calloc(GEO_BATCHES, sizeof(GeoBatch));  /* zeroed pages come from the system as they are used */
    geo.prims = calloc(GEO_PRIMS, sizeof(GeoPrim));
    geo.verts = calloc(GEO_VERTS, sizeof(GpuVertex));
    int want = 0;
#ifndef _WIN32
    long cores = sysconf(_SC_NPROCESSORS_ONLN);
    e = getenv("RT_GEO_THREADS");
    want = e ? atoi(e) : cores >= 6 ? 2 : cores >= 2 ? 1 : 0;
#ifdef __linux__
    /* the game's thread may be kept on the fast cores (rt_android.c), and its workers with it: one a core */
    cpu_set_t set;
    if (!e && !sched_getaffinity(0, sizeof(set), &set) && want > CPU_COUNT(&set) - 1) {
        /* and two more on the small cores, which have little else to do */
        g_geo_fast = CPU_COUNT(&set) - 1;
        want = g_geo_fast + (cores >= 6 ? 2 : 0);
    }
#endif
    if (want > GEO_WORKERS) want = GEO_WORKERS;
#endif
    if (want < 0) want = 0;
    for (int i = 0; i <= want; i++) if (!(geo.tmp[i] = malloc(65536 * sizeof(GeoVtx)))) return 0;
    if (!geo.b || !geo.prims || !geo.verts) return 0;
#ifndef _WIN32
    for (int i = 1; i <= want; i++) {
        pthread_t t;
        if (pthread_create(&t, NULL, geo_worker, (void *)(intptr_t)i)) break;
#ifdef __ANDROID__
        if (i > g_geo_fast) {
            cpu_set_t small;
            CPU_ZERO(&small);
            for (int k = 0; k < cores && k < CPU_SETSIZE; k++) if (!CPU_ISSET(k, &set)) CPU_SET(k, &small);
            sched_setaffinity(pthread_gettid_np(t), sizeof(small), &small);
        }
#endif
        pthread_detach(t);
        geo.workers++;
    }
#endif
    printf("[ge] triangles in batches, %d worker threads\n", geo.workers);
    geo.on = 1;
    return 1;
}

static void geo_close(void) {
    if (!geo.open) return;
    geo.open = 0;
    geo.nb++;
    geo_publish();
}

/* everything batched so far goes to the renderer, in order */
static void geo_drain(void) {
    if (geo.on != 1) return;
    geo_close();
    if (geo.nb == geo.drained) return;
    geo.drains++;
    geo.batches += geo.nb - geo.drained;
    for (; geo.drained < geo.nb; geo.drained++) {
        GeoBatch *b = GEO_AT(geo.drained);
        while (!geo_done(b)) if (!geo_take(0)) geo_relax();
        ge_stats.tris_raster += b->tris;
        ge_stats.verts_xformed += b->xformed;
        if (b->x.readuv) memcpy(g_last_uv, b->last_uv, sizeof(g_last_uv));
        if (b->f.nrm) memcpy(g_last_nrm, b->last_nrm, sizeof(g_last_nrm));
        if (b->n) rt_gpu_draw(&b->gd, b->out, b->n);
    }
    geo.np = geo.nv = 0;
    geo.npitches = geo.vram_verts = 0;
}

/* A draw without normals takes the last one read before it. Read ahead from the draw that has it, instead of waiting for
 * that batch: the games' shadows and glows are hundreds of single squares like that in a frame. */
static void geo_last_normal(void) {
    if (geo.nrm_batch <= geo.drained) return;  /* geo_drain left it in g_last_nrm */
    const GeoBatch *b = GEO_AT(geo.nrm_batch - 1);
    const GeoPrim *p = &geo.prims[geo.nrm_prim];
    if (b->f.wt) { geo_drain(); return; }  /* needs the bones too */
    uint32_t hi = p->count - 1;
    if (p->idx) {
        hi = 0;
        for (uint32_t i = 0; i < p->count; i++) {
            uint32_t ix = b->f.idx == 1 ? p->idx[i] : b->f.idx == 2 ? rd16(p->idx + 2 * i) : rd32(p->idx + 4 * i);
            if (ix > hi) hi = ix;
        }
    }
    RawV r;
    decode_vertex(&b->f, p->v + (size_t)hi * b->f.size, &r);
    memcpy(g_last_nrm, r.nrm, sizeof(g_last_nrm));
}

/* whether a batch waiting may draw into memory with rows of `pitch` bytes, or read its vertices from video memory */
static int geo_draws_to(uint32_t pitch) {
    if (geo.on != 1 || (geo.nb == geo.drained && !geo.open)) return 0;
    if (geo.vram_verts || geo.npitches > 4) return 1;
    for (int i = 0; i < geo.npitches; i++) if (geo.pitches[i] == pitch) return 1;
    return 0;
}

/* Takes a draw into a batch; 0: not one for here. dirty: the setup is new since the draw before. */
static int geo_draw(const VFmt *f, const uint8_t *v, const uint8_t *idx, uint32_t count, uint32_t prim, int dirty) {
    static GpuDraw gd;
    static int gd_ok;
    if (geo.on != 1 && (geo.on < 0 || !geo_start())) return 0;
    if (dirty || geo.clut != g_clut_version) { geo_close(); gd_ok = 0; }
    if (f->through || f->morph > 1 || prim < 3 || prim > 5 || count > 60000) { gd_ok = 0; return 0; }
    if (geo.matrices != ge_matrix_version) { geo_close(); geo.matrices = ge_matrix_version; }
    if (count < 3) return 1;
    uint32_t room = (prim == 3 ? count / 3 : count - 2) * 6;  /* a triangle cut by the near plane makes two */
    if (geo.nb - geo.drained + 2 > GEO_BATCHES || geo.np + 1 > GEO_PRIMS || geo.nv + room > GEO_VERTS) geo_drain();
    if (!gd_ok) {
        uint32_t ta = (D(GE_CMD_TEXADDR0) & 0xFFFFF0) | ((D(GE_CMD_TEXBUFWIDTH0) << 8) & 0x0F000000);
        if (R.tex && R.tfmt <= 3 && !R.swz && (ta & 0x0F000000) == VRAM) geo_drain();  /* maybe a texture the GPU drew */
        gpu_setup(&gd);
        gd.pixel_mapped = 0;
        geo.clut = g_clut_version;
        gd_ok = 1;
        /* a draw that lacks the coordinates or the normal it needs takes those of the vertex before it in the list */
        geo.serial = !X.readuv && (R.tex || (X.uvgen == 1 && X.projmode == 1));
        geo.need_nrm = !f->nrm && (X.needs_normal || X.uvgen == 1);
    }
    if (geo.serial) geo_drain();
    if (geo.need_nrm && !geo.open) geo_last_normal();
    if ((ge.vaddr & 0x0F000000) == VRAM) geo.vram_verts = 1;
    GeoBatch *b = GEO_AT(geo.nb);
    if (!geo.open) {
        uint32_t pitch = gd.fb_stride * (gd.fb_fmt == 3 ? 4u : 2u);
        int known = 0;
        for (int i = 0; i < geo.npitches && i < 4; i++) known |= geo.pitches[i] == pitch;
        if (!known) { if (geo.npitches < 4) geo.pitches[geo.npitches] = pitch; geo.npitches++; }
        b->gd = gd;
        b->gd.flat = X.flat;
        b->x = X;
        b->f = *f;
        memcpy(b->world, ge.world, sizeof(b->world));
        memcpy(b->tgen, ge.tgen, sizeof(b->tgen));
        if (f->wt) memcpy(b->bone, ge.bone, (size_t)f->nw * 12 * sizeof(float));
        if (X.uvgen == 2) {
            uint32_t ls = D(GE_CMD_TEXSHADELS);
            for (int j = 0; j < 2; j++) {
                for (int k = 0; k < 3; k++) b->shade[j][k] = F(GE_CMD_LX0 + 3 * ((ls >> (8 * j)) & 3) + k);
                normalize_or_001(b->shade[j]);
            }
        }
        b->matcol = (D(GE_CMD_MATERIALAMBIENT) & 0xFFFFFF) | (D(GE_CMD_MATERIALALPHA) & 0xFF) << 24;
        b->cull = (D(GE_CMD_CULLFACEENABLE) & 1) && !R.clear ? (D(GE_CMD_CULL) & 1) ? CULL_CCW : CULL_CW : CULL_OFF;
        b->gouraud = R.gouraud;
        b->proj = R.proj;
        b->form = GEO_FORM(f->tc, f->col, f->nrm, f->pos, f->wt);
        memcpy(b->last_uv, g_last_uv, sizeof(b->last_uv));
        memcpy(b->last_nrm, g_last_nrm, sizeof(b->last_nrm));
        b->first = geo.np;
        b->nprims = b->nverts = b->n = 0;
        b->tris = b->xformed = 0;
        b->out = geo.verts + geo.nv;
        b->done = 0;
        geo.open = 1;
    }
    if (f->nrm) { geo.nrm_batch = geo.nb + 1; geo.nrm_prim = geo.np; }
    GeoPrim *p = &geo.prims[geo.np++];
    p->v = v; p->idx = idx; p->count = count; p->prim = prim;
    b->nprims++;
    b->nverts += count;
    geo.nv += room;
    if (geo.serial) geo_drain();
    else if (b->nverts >= GEO_CLOSE || gd.clear_stencil) geo_close();  /* clear_stencil: each draw's first vertex counts */
    return 1;
}
