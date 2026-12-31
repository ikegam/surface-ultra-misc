/*
 * surface_apo: LADSPA plugin that runs the Surface Laptop Ultra speaker processing chain
 * (volume-dependent EQs, 8-band DRC, "Crystal" band limiters, lookahead output limiter)
 * from a tuning file generated out of the user's own Windows install.
 *
 * Tuning file: $SURFACE_APO_TUNING, else ~/.local/share/surface-apo/tuning.txt
 * (lines "key v1 v2 ..."; written by surface_apo_tuning.py).
 *
 * Ports: in L/R, out L/R, control "volume_db" (endpoint volume in dB, picks the
 * volume-dependent parameter sets), control "set" (-1 = from volume_db, 0..9 = force),
 * control "pre_gain_db" (extra gain at the chain input, for a louder top end).
 * The volume gain itself is not applied here: PipeWire applies the sink volume before
 * the graph, the same order as the Windows chain.
 */
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ---- minimal LADSPA ABI ---- */
typedef float LADSPA_Data;
typedef void *LADSPA_Handle;
typedef int LADSPA_Properties;
typedef int LADSPA_PortDescriptor;
typedef int LADSPA_PortRangeHintDescriptor;
typedef struct { LADSPA_PortRangeHintDescriptor HintDescriptor; LADSPA_Data LowerBound, UpperBound; } LADSPA_PortRangeHint;
typedef struct _LADSPA_Descriptor {
	unsigned long UniqueID; const char *Label; LADSPA_Properties Properties;
	const char *Name, *Maker, *Copyright; unsigned long PortCount;
	const LADSPA_PortDescriptor *PortDescriptors; const char *const *PortNames;
	const LADSPA_PortRangeHint *PortRangeHints; void *ImplementationData;
	LADSPA_Handle (*instantiate)(const struct _LADSPA_Descriptor *, unsigned long);
	void (*connect_port)(LADSPA_Handle, unsigned long, LADSPA_Data *);
	void (*activate)(LADSPA_Handle);
	void (*run)(LADSPA_Handle, unsigned long);
	void (*run_adding)(LADSPA_Handle, unsigned long);
	void (*set_run_adding_gain)(LADSPA_Handle, LADSPA_Data);
	void (*deactivate)(LADSPA_Handle);
	void (*cleanup)(LADSPA_Handle);
} LADSPA_Descriptor;
#define PI_IN 0x1
#define PI_OUT 0x2
#define PI_CTL 0x4
#define PI_AUD 0x8
#define HINT_BOUNDED (0x1 | 0x2)
#define HINT_DEFAULT_0 0x200
#define HINT_DEFAULT_MIN 0x40

/* ---- fast math as used by the Windows chain ---- */
static inline float fast_db(float x)
{
	union { float f; uint32_t u; } v = { .f = x }, m;
	int e = (int)((v.u >> 23) & 0xff) - 127;
	m.u = (v.u & 0x7fffff) | 0x3f800000;
	float mm = 2.0f * (m.f - 1.5f);
	return 6.0206f * (float)e + 2.9805260f * mm + (3.5255146f - 0.5113740f * mm * mm);
}
static inline float fast_exp_db(float db) /* ~10^(db/20) */
{
	union { int32_t i; float f; } v;
	v.i = (int32_t)(1064985216.0f + 1393317.625f * db);
	return v.f;
}
static inline float fast_a120(float db) /* ~10^(db/120) */
{
	union { int32_t i; float f; } v;
	v.i = (int32_t)(1064985216.0f + 232219.609375f * db);
	return v.f;
}

typedef struct { float b0, b1, b2, a1, a2; } Coef;
typedef struct { float s1, s2; } State;
static inline float bq(const Coef *c, State *s, float x)
{
	float y = s->s1 + c->b0 * x;
	s->s1 = s->s2 - c->a1 * y + c->b1 * x;
	s->s2 = c->b2 * x - c->a2 * y;
	return y;
}

/* smoother shared by DRC bands, Crystal and the output limiter */
typedef struct { float a_att, a_rel; int hold, cnt; float g; } Smooth;
static float tc(float fs, float ms) { return ms > 0 ? expf(-logf(9.0f) / (fs * ms * 1e-3f)) : 0.0f; }
static void sm_init(Smooth *s, float fs, float att, float hold, float rel)
{
	s->a_att = tc(fs, att); s->a_rel = tc(fs, rel);
	s->hold = (int)(fs * hold * 1e-3f + 0.5f); s->cnt = 0; s->g = 0;
}
static inline void sm_run(Smooth *s, float tgt)
{
	if (tgt <= s->g) { s->cnt = 0; s->g = s->a_att * s->g + (1 - s->a_att) * tgt; }
	else if (s->cnt < s->hold) s->cnt++;
	else s->g = s->a_rel * s->g + (1 - s->a_rel) * tgt;
}

/* ---- tuning ---- */
#define NSET 10
typedef struct {
	Coef main_eq[2][8];
	float vd_table[3][9]; Coef vd[3][NSET][2];          /* LS, PN, HS */
	float mb_xo[7], mb_table[9];
	float mb_thr[NSET][8], mb_ratio[NSET][8], mb_pre[NSET][8], mb_olim[NSET][8];
	float mb_att[8], mb_hold[8], mb_rel[8];
	int cr_n; float cr_f0[5], cr_bw[5], cr_lim[5], cr_att[5], cr_hold[5], cr_rel[5]; Coef cr_bpf[5][3];
	float ol_att, ol_hold, ol_rel, ol_la;
	int ok;
} Tuning;

static int rd(FILE *f, const char *key, float *v, int n)
{
	char line[16384];
	rewind(f);
	size_t kl = strlen(key);
	while (fgets(line, sizeof line, f)) {
		if (strncmp(line, key, kl) || line[kl] != ' ') continue;
		char *p = line + kl;
		for (int i = 0; i < n; i++) { char *e; v[i] = strtof(p, &e); if (e == p) return -1; p = e; }
		return 0;
	}
	return -1;
}
static int load(Tuning *t)
{
	char path[1024];
	const char *env = getenv("SURFACE_APO_TUNING");
	if (env) snprintf(path, sizeof path, "%s", env);
	else snprintf(path, sizeof path, "%s/.local/share/surface-apo/tuning.txt", getenv("HOME") ? getenv("HOME") : "");
	FILE *f = fopen(path, "r");
	if (!f) { fprintf(stderr, "surface_apo: cannot open %s\n", path); return -1; }
	float buf[200]; int err = 0;
	err |= rd(f, "main_eq", buf, 80);
	for (int k = 0; k < 8; k++) for (int c = 0; c < 2; c++) memcpy(&t->main_eq[c][k], &buf[(2 * k + c) * 5], sizeof(Coef));
	const char *vdn[3] = { "vd_ls", "vd_pn", "vd_hs" };
	for (int j = 0; j < 3; j++) {
		char k[32];
		snprintf(k, sizeof k, "%s_table", vdn[j]); err |= rd(f, k, t->vd_table[j], 9);
		err |= rd(f, vdn[j], buf, 100);
		for (int s = 0; s < NSET; s++) for (int c = 0; c < 2; c++) memcpy(&t->vd[j][s][c], &buf[s * 10 + c * 5], sizeof(Coef));
	}
	err |= rd(f, "mb_xo", t->mb_xo, 7); err |= rd(f, "mb_table", t->mb_table, 9);
	err |= rd(f, "mb_thr", &t->mb_thr[0][0], 80); err |= rd(f, "mb_ratio", &t->mb_ratio[0][0], 80);
	err |= rd(f, "mb_pre", &t->mb_pre[0][0], 80); err |= rd(f, "mb_olim", &t->mb_olim[0][0], 80);
	err |= rd(f, "mb_att", t->mb_att, 8); err |= rd(f, "mb_hold", t->mb_hold, 8); err |= rd(f, "mb_rel", t->mb_rel, 8);
	float n; err |= rd(f, "cr_n", &n, 1); t->cr_n = (int)n; if (t->cr_n > 5) t->cr_n = 5;
	err |= rd(f, "cr_f0", t->cr_f0, 5); err |= rd(f, "cr_bw", t->cr_bw, 5); err |= rd(f, "cr_lim", t->cr_lim, 5);
	err |= rd(f, "cr_att", t->cr_att, 5); err |= rd(f, "cr_hold", t->cr_hold, 5); err |= rd(f, "cr_rel", t->cr_rel, 5);
	err |= rd(f, "cr_bpf", buf, 75); memcpy(t->cr_bpf, buf, sizeof(t->cr_bpf));
	float ol[4]; err |= rd(f, "ol", ol, 4); t->ol_att = ol[0]; t->ol_hold = ol[1]; t->ol_rel = ol[2]; t->ol_la = ol[3];
	fclose(f);
	if (err) fprintf(stderr, "surface_apo: incomplete tuning file %s\n", path);
	t->ok = !err;
	return err ? -1 : 0;
}

/* ---- instance ---- */
#define OL_MAX 4800
typedef struct {
	float *in[2], *out[2], *p_vol, *p_set, *p_pre;
	float fs; Tuning t;
	State eq_s[2][8], vd_s[3][2];
	Coef xlp[7], xhp[7], xap[7];
	State xs[2][38];
	Smooth mb[8];
	State cr_bp[5][2][3], cr_pk[5][2][3]; Smooth cr[5]; float cr_w0c[5], cr_alpha[5];
	float ol_buf[2][OL_MAX]; int ol_len, ol_pos; Smooth ol;
	/* sliding-window peak over the lookahead buffer (monotonic queue of sample counters) */
	uint32_t dq_t[OL_MAX]; float dq_v[OL_MAX]; int dq_h, dq_n; uint32_t ol_t;
} Apo;

static void xo_design(Apo *a)
{
	for (int i = 0; i < 7; i++) {
		float w0 = 2.0f * (float)M_PI * a->t.mb_xo[i] / a->fs, c = cosf(w0), s = sinf(w0);
		float al = 0.70710677f * s, a0 = 1 + al, a1 = -2 * c / a0, a2 = (1 - al) / a0;
		a->xlp[i] = (Coef){ (1 - c) / 2 / a0, (1 - c) / a0, (1 - c) / 2 / a0, a1, a2 };
		a->xhp[i] = (Coef){ (1 + c) / 2 / a0, -(1 + c) / a0, (1 + c) / 2 / a0, a1, a2 };
		a->xap[i] = (Coef){ (1 - al) / a0, -2 * c / a0, 1.0f, a1, a2 };
	}
}

static LADSPA_Handle inst(const LADSPA_Descriptor *d, unsigned long fs)
{
	(void)d;
	Apo *a = calloc(1, sizeof *a);
	a->fs = (float)fs;
	if (load(&a->t)) { /* pass-through if the tuning is missing */ }
	return a;
}
static void conn(LADSPA_Handle h, unsigned long p, LADSPA_Data *d)
{
	Apo *a = h;
	switch (p) { case 0: a->in[0] = d; break; case 1: a->in[1] = d; break; case 2: a->out[0] = d; break;
	case 3: a->out[1] = d; break; case 4: a->p_vol = d; break; case 5: a->p_set = d; break; case 6: a->p_pre = d; break; }
}
static void act(LADSPA_Handle h)
{
	Apo *a = h; Tuning *t = &a->t;
	memset(a->eq_s, 0, sizeof a->eq_s); memset(a->vd_s, 0, sizeof a->vd_s); memset(a->xs, 0, sizeof a->xs);
	memset(a->cr_bp, 0, sizeof a->cr_bp); memset(a->cr_pk, 0, sizeof a->cr_pk); memset(a->ol_buf, 0, sizeof a->ol_buf);
	if (!t->ok) return;
	xo_design(a);
	for (int b = 0; b < 8; b++) sm_init(&a->mb[b], a->fs, t->mb_att[b], t->mb_hold[b], t->mb_rel[b]);
	for (int i = 0; i < t->cr_n; i++) {
		sm_init(&a->cr[i], a->fs, t->cr_att[i], t->cr_hold[i], t->cr_rel[i]);
		float w0 = 2.0f * (float)M_PI * t->cr_f0[i] / a->fs;
		a->cr_w0c[i] = cosf(w0); a->cr_alpha[i] = sinf(w0) * 0.5f * t->cr_bw[i] / t->cr_f0[i];
	}
	a->ol_len = (int)lroundf(t->ol_la * 1e-3f * a->fs); if (a->ol_len > OL_MAX) a->ol_len = OL_MAX; if (a->ol_len < 1) a->ol_len = 1;
	a->ol_pos = 0; a->dq_h = a->dq_n = 0; a->ol_t = 0;
	sm_init(&a->ol, a->fs, t->ol_att, t->ol_hold, t->ol_rel);
}

static int pick(const float *table, float v) /* number of entries >= v */
{
	int i = 0;
	while (i < 9 && !(table[i] < v)) i++;
	return i;
}

static void run(LADSPA_Handle h, unsigned long n)
{
	Apo *a = h; Tuning *t = &a->t;
	if (!t->ok) { for (int c = 0; c < 2; c++) if (a->out[c] != a->in[c]) memcpy(a->out[c], a->in[c], n * sizeof(float)); return; }
	float vol = a->p_vol ? *a->p_vol : 0.0f;
	int force = a->p_set ? (int)lrintf(*a->p_set) : -1;
	int vset[3], mset;
	for (int j = 0; j < 3; j++) vset[j] = (force >= 0 && force < NSET) ? force : pick(t->vd_table[j], vol);
	mset = (force >= 0 && force < NSET) ? force : pick(t->mb_table, vol);

	float pre = (a->p_pre && *a->p_pre != 0.0f) ? powf(10.0f, *a->p_pre / 20.0f) : 1.0f;
	for (unsigned long i = 0; i < n; i++) {
		float x[2] = { a->in[0][i] * pre, a->in[1][i] * pre };
		float band[8][2];
		for (int c = 0; c < 2; c++) {
			float v = x[c];
			for (int k = 0; k < 8; k++) v = bq(&t->main_eq[c][k], &a->eq_s[c][k], v);
			for (int j = 0; j < 3; j++) v = bq(&t->vd[j][vset[j]][c], &a->vd_s[j][c], v);
			/* crossover tree, 38 biquads per channel */
			State *s = a->xs[c]; int q = 0;
			float u = bq(&a->xlp[3], &s[q++], v); u = bq(&a->xlp[3], &s[q++], u);
			u = bq(&a->xap[4], &s[q++], u); u = bq(&a->xap[5], &s[q++], u); u = bq(&a->xap[6], &s[q++], u);
			float l1 = bq(&a->xlp[1], &s[q++], u); l1 = bq(&a->xlp[1], &s[q++], l1); l1 = bq(&a->xap[2], &s[q++], l1);
			float t0 = bq(&a->xlp[0], &s[q++], l1); band[0][c] = bq(&a->xlp[0], &s[q++], t0);
			float t1 = bq(&a->xhp[0], &s[q++], l1); band[1][c] = bq(&a->xhp[0], &s[q++], t1);
			float h1 = bq(&a->xhp[1], &s[q++], u); h1 = bq(&a->xhp[1], &s[q++], h1); h1 = bq(&a->xap[0], &s[q++], h1);
			float t2 = bq(&a->xlp[2], &s[q++], h1); band[2][c] = bq(&a->xlp[2], &s[q++], t2);
			float t3 = bq(&a->xhp[2], &s[q++], h1); band[3][c] = bq(&a->xhp[2], &s[q++], t3);
			float w = bq(&a->xhp[3], &s[q++], v); w = bq(&a->xhp[3], &s[q++], w);
			w = bq(&a->xap[0], &s[q++], w); w = bq(&a->xap[1], &s[q++], w); w = bq(&a->xap[2], &s[q++], w);
			float l5 = bq(&a->xlp[5], &s[q++], w); l5 = bq(&a->xlp[5], &s[q++], l5); l5 = bq(&a->xap[6], &s[q++], l5);
			float t4 = bq(&a->xlp[4], &s[q++], l5); band[4][c] = bq(&a->xlp[4], &s[q++], t4);
			float t5 = bq(&a->xhp[4], &s[q++], l5); band[5][c] = bq(&a->xhp[4], &s[q++], t5);
			float h5 = bq(&a->xhp[5], &s[q++], w); h5 = bq(&a->xhp[5], &s[q++], h5); h5 = bq(&a->xap[4], &s[q++], h5);
			float t6 = bq(&a->xlp[6], &s[q++], h5); band[6][c] = bq(&a->xlp[6], &s[q++], t6);
			float t7 = bq(&a->xhp[6], &s[q++], h5); band[7][c] = bq(&a->xhp[6], &s[q++], t7);
		}
		/* per-band linked compressor */
		float y[2] = { 0, 0 };
		for (int b = 0; b < 8; b++) {
			float pk = fmaxf(fmaxf(fabsf(band[b][0]), fabsf(band[b][1])), 1.1921e-7f);
			float pre = t->mb_pre[mset][b], thr = t->mb_thr[mset][b], r = t->mb_ratio[mset][b];
			float lvl = pre + fast_db(pk);
			float o = fminf(fminf((lvl - thr) / r + thr, lvl), t->mb_olim[mset][b]);
			sm_run(&a->mb[b], o - lvl);
			float gg = fast_exp_db(a->mb[b].g + pre);
			y[0] += band[b][0] * gg; y[1] += band[b][1] * gg;
		}
		/* Crystal: band-pass sidechain -> cut-only peaking (3 sections) */
		for (int k = 0; k < t->cr_n; k++) {
			float bp[2];
			for (int c = 0; c < 2; c++) {
				float v = y[c];
				for (int j = 0; j < 3; j++) v = bq(&t->cr_bpf[k][j], &a->cr_bp[k][c][j], v);
				bp[c] = v;
			}
			float pk = fmaxf(fmaxf(fabsf(bp[0]), fabsf(bp[1])), 1.19e-7f);
			float tg = fminf(0.0f, t->cr_lim[k] - fast_db(pk));
			sm_run(&a->cr[k], tg);
			float A = fast_a120(a->cr[k].g), al = a->cr_alpha[k], cc = a->cr_w0c[k];
			float d = 1 + al / A;
			Coef pc = { (1 + al * A) / d, -2 * cc / d, (1 - al * A) / d, -2 * cc / d, (1 - al / A) / d };
			for (int c = 0; c < 2; c++)
				for (int j = 0; j < 3; j++) y[c] = bq(&pc, &a->cr_pk[k][c][j], y[c]);
		}
		/* output limiter with lookahead */
		a->ol_buf[0][a->ol_pos] = y[0]; a->ol_buf[1][a->ol_pos] = y[1];
		/* peak of the last ol_len samples (the buffer), same result as scanning it */
		{
			float m = fmaxf(fabsf(y[0]), fabsf(y[1]));
			uint32_t now = a->ol_t++;
			while (a->dq_n && a->dq_v[(a->dq_h + a->dq_n - 1) % OL_MAX] <= m) a->dq_n--;
			a->dq_t[(a->dq_h + a->dq_n) % OL_MAX] = now; a->dq_v[(a->dq_h + a->dq_n) % OL_MAX] = m; a->dq_n++;
			while (now - a->dq_t[a->dq_h] >= (uint32_t)a->ol_len) { a->dq_h = (a->dq_h + 1) % OL_MAX; a->dq_n--; }
		}
		float pk = fmaxf(a->dq_v[a->dq_h], 1.1921e-7f);
		sm_run(&a->ol, fminf(0.0f, -fast_db(pk)));
		int rp = (a->ol_pos + 1) % a->ol_len; /* oldest sample = L-1 samples ago */
		float gg = fast_exp_db(a->ol.g);
		a->out[0][i] = a->ol_buf[0][rp] * gg;
		a->out[1][i] = a->ol_buf[1][rp] * gg;
		a->ol_pos = rp;
	}
}
static void clean(LADSPA_Handle h) { free(h); }

static const LADSPA_PortDescriptor pd[7] = { PI_IN | PI_AUD, PI_IN | PI_AUD, PI_OUT | PI_AUD, PI_OUT | PI_AUD, PI_IN | PI_CTL, PI_IN | PI_CTL, PI_IN | PI_CTL };
static const char *const pn[7] = { "In L", "In R", "Out L", "Out R", "volume_db", "set", "pre_gain_db" };
static const LADSPA_PortRangeHint ph[7] = { { 0, 0, 0 }, { 0, 0, 0 }, { 0, 0, 0 }, { 0, 0, 0 },
	{ HINT_BOUNDED | HINT_DEFAULT_0, -144, 30 }, { HINT_BOUNDED | HINT_DEFAULT_MIN, -1, 9 }, { HINT_BOUNDED | HINT_DEFAULT_0, -144, 30 } };
static const LADSPA_Descriptor desc = {
	0x5a7f01, "surface_apo", 0, "Surface Laptop Ultra speaker chain (from the Windows tuning)", "local", "local",
	7, pd, pn, ph, NULL, inst, conn, act, run, NULL, NULL, NULL, clean,
};
const LADSPA_Descriptor *ladspa_descriptor(unsigned long i) { return i == 0 ? &desc : NULL; }
