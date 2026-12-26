/*
 * d_apo: run your own copy of D's speaker APO DLL (ARM64 Windows) inside
 * PipeWire as a LADSPA plugin, through peload.
 *
 * It drives the DLL like the Windows audio engine does: DllGetClassObject -> CreateInstance ->
 * IAudioProcessingObject::Initialize(APOInitSystemEffects2 with the endpoint property stores)
 * -> LockForProcess(float32, stereo, 48 kHz) -> APOProcess per period. The D parameters
 * are the ones Windows wrote for the speaker endpoint (d_props.py).
 *
 * Paths: $D_APO_DLL (default: the one *.dll in ~/.local/lib/surface-apo/d/),
 *        profiles: ~/.local/share/surface-apo/d-profiles.txt lists the profiles and
 *        d-props-<profile>.txt holds each one (d_profiles.py); without them,
 *        ~/.local/share/surface-apo/d-props.txt. The control port "profile" selects one
 *        (index in the list; -1 = the name in ~/.config/surface-apo/d-profile). A switch builds a
 *        new APO instance on a worker thread and swaps it in between two periods.
 * Build with -ffixed-x18 (see peload.h).
 */
#define _GNU_SOURCE
#include "peload.h"
#include <pthread.h>
#include <stdatomic.h>
#include <time.h>
#include <stdio.h>
#include <dirent.h>
#include <strings.h>
#include <stdlib.h>
#include <string.h>

typedef int32_t HRESULT; typedef uint32_t DWORD; typedef uint32_t ULONG; typedef int32_t BOOL;
typedef struct { uint32_t d1; uint16_t d2, d3; uint8_t d4[8]; } GUID;
typedef struct { GUID fmtid; DWORD pid; } PKEY;
typedef struct { uint16_t vt, r1, r2, r3; union { uint32_t ul; WCHAR16 *pwsz; struct { ULONG cb; uint32_t pad; uint8_t *p; } blob; } u; } PV;
_Static_assert(sizeof(PV) == 24, "PROPVARIANT");

static int geq(const GUID *a, const GUID *b) { return !memcmp(a, b, 16); }
static const GUID IID_IUnknown_ = { 0, 0, 0, { 0xC0, 0, 0, 0, 0, 0, 0, 0x46 } };
static const GUID IID_IPropertyStore_ = { 0x886d8eeb, 0x8cf2, 0x4446, { 0x8d, 0x02, 0xcd, 0xba, 0x1d, 0xbd, 0xcf, 0x99 } };
static const GUID IID_IMMDevice_ = { 0xD666063F, 0x1587, 0x4E43, { 0x81, 0xF1, 0xB9, 0x48, 0xE8, 0x07, 0x36, 0x3F } };
static const GUID IID_IMMDeviceCollection_ = { 0x0BD7A1BE, 0x7A1A, 0x44DB, { 0x83, 0x97, 0xCC, 0x53, 0x92, 0x38, 0x7B, 0x5E } };
static const GUID IID_IClassFactory_ = { 0x00000001, 0, 0, { 0xC0, 0, 0, 0, 0, 0, 0, 0x46 } };
static const GUID IID_IAPO = { 0xFD7F2B29, 0x24D0, 0x4b5c, { 0xB1, 0x77, 0x59, 0x2C, 0x39, 0xF9, 0xCA, 0x10 } };
static const GUID IID_IAPORT = { 0x9E1D6A6D, 0xDDBC, 0x4E95, { 0xA4, 0xC7, 0xAD, 0x64, 0xBA, 0x37, 0x84, 0x6C } };
static const GUID IID_IAPOCFG = { 0x0E5ED805, 0xABA6, 0x49c3, { 0x8F, 0x9A, 0x2B, 0x8C, 0x88, 0x9C, 0x4F, 0xA8 } };
static const GUID CLSID_D_VR = { 0xE77F483A, 0xE3A7, 0x4647, { 0xB3, 0xAB, 0x51, 0xFD, 0x99, 0x0F, 0x55, 0xBA } };
static const GUID FX_FMTID = { 0xf112024a, 0xfe30, 0x42a8, { 0x80, 0xab, 0x8d, 0xd8, 0x25, 0xa0, 0x6f, 0x78 } };
static const GUID EP_FMTID = { 0x1da5d803, 0xd492, 0x4edd, { 0x8c, 0x23, 0xe0, 0xc0, 0xff, 0xee, 0x7f, 0x0e } };
static const GUID MODE_DEFAULT = { 0xc18e2f7e, 0x933d, 0x4965, { 0xb7, 0xd1, 0x1e, 0xef, 0x22, 0x8d, 0x2a, 0xf3 } };
static const GUID KSFMT_FLOAT = { 0x00000003, 0x0000, 0x0010, { 0x80, 0x00, 0x00, 0xaa, 0x00, 0x38, 0x9b, 0x71 } };

static WCHAR16 *wdup_a(const char *s) { size_t n = strlen(s); WCHAR16 *w = malloc((n + 1) * 2); for (size_t i = 0; i <= n; i++) w[i] = (unsigned char)s[i]; return w; }
static void *cotask_dup(const void *p, size_t n) { void *q = malloc(n ? n : 1); memcpy(q, p, n); return q; } /* CoTaskMemFree = free */

/* ---------------------------------------------------------------- IPropertyStore */
#define MAXP 128
typedef struct { const void *vtbl; int n; PKEY key[MAXP]; PV val[MAXP]; } Store;
static __attribute__((used)) HRESULT ps_qi_c(Store *s, const GUID *r, void **o)
{ if (geq(r, &IID_IUnknown_) || geq(r, &IID_IPropertyStore_)) { *o = s; return 0; } *o = NULL; return (HRESULT)0x80004002; }
static __attribute__((used)) ULONG ps_ref_c(Store *s) { (void)s; return 2; }
static __attribute__((used)) HRESULT ps_count_c(Store *s, DWORD *c) { *c = s->n; return 0; }
static __attribute__((used)) HRESULT ps_getat_c(Store *s, DWORD i, PKEY *k) { if ((int)i >= s->n) return (HRESULT)0x80070057; *k = s->key[i]; return 0; }
static __attribute__((used)) HRESULT ps_get_c(Store *s, const PKEY *k, PV *v)
{
	for (int i = 0; i < s->n; i++)
		if (geq(&s->key[i].fmtid, &k->fmtid) && s->key[i].pid == k->pid) {
			*v = s->val[i];
			if (v->vt == 31) { size_t n = 0; while (s->val[i].u.pwsz[n]) n++; v->u.pwsz = cotask_dup(s->val[i].u.pwsz, (n + 1) * 2); }
			if (v->vt == 65) v->u.blob.p = cotask_dup(s->val[i].u.blob.p, s->val[i].u.blob.cb);
			return 0;
		}
	memset(v, 0, sizeof *v);
	return 0;
}
static __attribute__((used)) HRESULT ps_set_c(Store *s, const PKEY *k, const PV *v) { (void)s; (void)k; (void)v; return 0; }
static __attribute__((used)) HRESULT ps_commit_c(Store *s) { (void)s; return 0; }
WINCB(ps_qi); WINCB(ps_ref); WINCB(ps_count); WINCB(ps_getat); WINCB(ps_get); WINCB(ps_set); WINCB(ps_commit);
static void *const ps_vtbl[] = { ps_qi, ps_ref, ps_ref, ps_count, ps_getat, ps_get, ps_set, ps_commit };
static void st_u32(Store *s, const GUID *f, DWORD pid, DWORD v) { s->key[s->n] = (PKEY){ *f, pid }; memset(&s->val[s->n], 0, 24); s->val[s->n].vt = 19; s->val[s->n].u.ul = v; s->n++; }
static void st_str(Store *s, const GUID *f, DWORD pid, WCHAR16 *w) { s->key[s->n] = (PKEY){ *f, pid }; memset(&s->val[s->n], 0, 24); s->val[s->n].vt = 31; s->val[s->n].u.pwsz = w; s->n++; }
static void st_blob(Store *s, const GUID *f, DWORD pid, uint8_t *d, ULONG n) { s->key[s->n] = (PKEY){ *f, pid }; memset(&s->val[s->n], 0, 24); s->val[s->n].vt = 65; s->val[s->n].u.blob.cb = n; s->val[s->n].u.blob.p = d; s->n++; }

/* ---------------------------------------------------------------- IMMDevice(+Collection) */
typedef struct { const void *vtbl; Store *props; } Dev;
static __attribute__((used)) HRESULT dv_qi_c(Dev *d, const GUID *r, void **o) { if (geq(r, &IID_IUnknown_) || geq(r, &IID_IMMDevice_)) { *o = d; return 0; } *o = NULL; return (HRESULT)0x80004002; }
static __attribute__((used)) ULONG dv_ref_c(Dev *d) { (void)d; return 2; }
static __attribute__((used)) HRESULT dv_act_c(Dev *d, const GUID *r, DWORD c, PV *p, void **o) { (void)d; (void)r; (void)c; (void)p; *o = NULL; return (HRESULT)0x80004002; }
static __attribute__((used)) HRESULT dv_open_c(Dev *d, DWORD a, void **o) { (void)a; *o = d->props; return 0; }
static __attribute__((used)) HRESULT dv_id_c(Dev *d, WCHAR16 **id) { (void)d; WCHAR16 *w = wdup_a("{0.0.0.00000000}.{0c9ffa63-37f7-41e7-bbab-297d61dd14a8}"); *id = w; return 0; }
static __attribute__((used)) HRESULT dv_state_c(Dev *d, DWORD *s) { (void)d; *s = 1; return 0; }
WINCB(dv_qi); WINCB(dv_ref); WINCB(dv_act); WINCB(dv_open); WINCB(dv_id); WINCB(dv_state);
static void *const dv_vtbl[] = { dv_qi, dv_ref, dv_ref, dv_act, dv_open, dv_id, dv_state };
typedef struct { const void *vtbl; Dev *dev; } Coll;
static __attribute__((used)) HRESULT co_qi_c(Coll *c, const GUID *r, void **o) { if (geq(r, &IID_IUnknown_) || geq(r, &IID_IMMDeviceCollection_)) { *o = c; return 0; } *o = NULL; return (HRESULT)0x80004002; }
static __attribute__((used)) ULONG co_ref_c(Coll *c) { (void)c; return 2; }
static __attribute__((used)) HRESULT co_count_c(Coll *c, uint32_t *n) { (void)c; *n = 1; return 0; }
static __attribute__((used)) HRESULT co_item_c(Coll *c, uint32_t i, void **d) { if (i) return (HRESULT)0x80070057; *d = c->dev; return 0; }
WINCB(co_qi); WINCB(co_ref); WINCB(co_count); WINCB(co_item);
static void *const co_vtbl[] = { co_qi, co_ref, co_ref, co_count, co_item };

/* ---------------------------------------------------------------- IAudioMediaType */
#pragma pack(push, 1)
typedef struct { uint16_t tag, ch; uint32_t rate, bps; uint16_t align, bits, cb; uint16_t valid; uint32_t mask; GUID sub; } WFX;
#pragma pack(pop)
typedef struct { GUID type; uint32_t spf, bpc, valid; float fps; uint32_t mask; } UAF;
typedef struct { const void *vtbl; WFX wfx; } MT;
static __attribute__((used)) HRESULT mt_qi_c(MT *t, const GUID *r, void **o) { (void)r; *o = t; return 0; }
static __attribute__((used)) ULONG mt_ref_c(MT *t) { (void)t; return 2; }
static __attribute__((used)) HRESULT mt_comp_c(MT *t, BOOL *b) { (void)t; *b = 0; return 0; }
static __attribute__((used)) HRESULT mt_eq_c(MT *t, void *o, DWORD *f) { (void)t; (void)o; *f = 0xf; return 0; }
static __attribute__((used)) const WFX *mt_get_c(MT *t) { return &t->wfx; }
static __attribute__((used)) HRESULT mt_unc_c(MT *t, UAF *u) { u->type = KSFMT_FLOAT; u->spf = 2; u->bpc = 4; u->valid = 32; u->fps = 48000.0f; u->mask = t->wfx.mask; return 0; }
WINCB(mt_qi); WINCB(mt_ref); WINCB(mt_comp); WINCB(mt_eq); WINCB(mt_get); WINCB(mt_unc);
static void *const mt_vtbl[] = { mt_qi, mt_ref, mt_ref, mt_comp, mt_eq, mt_get, mt_unc };

/* ---------------------------------------------------------------- APO ABI */
typedef struct { uintptr_t buf; uint32_t valid, flags, sig; } ACP;                 /* APO_CONNECTION_PROPERTY */
typedef struct { uint32_t type; uintptr_t buf; uint32_t max; void *fmt; uint32_t sig; } ACD; /* APO_CONNECTION_DESCRIPTOR */
typedef struct {
	uint32_t cbSize; GUID clsid; void *ep, *fx, *reserved, *coll; uint32_t dev, conn; GUID mode; BOOL discovery;
} INIT2;
_Static_assert(sizeof(INIT2) == 0x58, "APOInitSystemEffects2");
typedef void **COM; /* object pointer: *obj = vtable */
#define VT(o, i) (((void **)*(o))[i])

typedef struct {
	COM apo, rt, cfg;
	Store ep, fx; Dev dev; Coll coll; MT fmt;
	float *in, *out; uint32_t max;
	ACP ci, co; ACP *pci, *pco;
	int ok;
} Apo;

static int hexv(int c) { return c >= 'a' ? c - 'a' + 10 : c >= 'A' ? c - 'A' + 10 : c - '0'; }
static void *g_dll; static pthread_mutex_t g_init = PTHREAD_MUTEX_INITIALIZER;

static char *path_or(const char *env, const char *rel)
{
	const char *e = getenv(env); static char b[2][1024]; static int k; char *r = b[k++ & 1];
	if (e) snprintf(r, 1024, "%s", e); else snprintf(r, 1024, "%s/%s", getenv("HOME") ? getenv("HOME") : "", rel);
	return r;
}

/* $D_APO_DLL, else the one DLL install.sh copied into ~/.local/lib/surface-apo/d/ */
static const char *dll_path(void)
{
	static char p[1024];
	const char *e = getenv("D_APO_DLL");
	if (e && *e) return e;
	snprintf(p, sizeof p, "%s/.local/lib/surface-apo/d", getenv("HOME") ? getenv("HOME") : "");
	DIR *d = opendir(p);
	if (d) {
		struct dirent *de;
		while ((de = readdir(d))) {
			size_t l = strlen(de->d_name);
			if (l > 4 && !strcasecmp(de->d_name + l - 4, ".dll")) { strncat(p, "/", sizeof p - strlen(p) - 1); strncat(p, de->d_name, sizeof p - strlen(p) - 1); break; }
		}
		closedir(d);
	}
	return p;
}
static int apo_open(Apo *a, uint32_t maxframes, const char *pp)
{
	memset(a, 0, sizeof *a);
	pthread_mutex_lock(&g_init);
	if (!g_dll) g_dll = pe_load(dll_path());
	pthread_mutex_unlock(&g_init);
	if (!g_dll) return -1;

	a->ep.vtbl = ps_vtbl; a->fx.vtbl = ps_vtbl;
	st_u32(&a->ep, &EP_FMTID, 0, 1); /* FormFactor = Speakers */
	st_str(&a->ep, &EP_FMTID, 4, wdup_a("{0c9ffa63-37f7-41e7-bbab-297d61dd14a8}")); /* endpoint GUID */
	FILE *f = fopen(pp, "r");
	if (!f) { fprintf(stderr, "d_apo: cannot open %s\n", pp); return -1; }
	char line[8192];
	while (fgets(line, sizeof line, f)) {
		unsigned pid; char type[16], val[8000];
		if (sscanf(line, "%u %15s %7999s", &pid, type, val) != 3) continue;
		if (!strcmp(type, "u32")) { DWORD v = (DWORD)strtoul(val, NULL, 0); st_u32(&a->fx, &FX_FMTID, pid, v); st_u32(&a->ep, &FX_FMTID, pid, v); }
		else if (!strcmp(type, "blob")) {
			ULONG n = strlen(val) / 2; uint8_t *d = malloc(n);
			for (ULONG i = 0; i < n; i++) d[i] = hexv(val[2 * i]) << 4 | hexv(val[2 * i + 1]);
			st_blob(&a->fx, &FX_FMTID, pid, d, n); st_blob(&a->ep, &FX_FMTID, pid, d, n);
		}
	}
	fclose(f);

	HRESULT (*gco)(const GUID *, const GUID *, void **) = pe_export(g_dll, "DllGetClassObject");
	COM cf; HRESULT hr = WIN(gco(&CLSID_D_VR, &IID_IClassFactory_, (void **)&cf));
	if (hr < 0) { fprintf(stderr, "d_apo: DllGetClassObject %08x\n", hr); return -1; }
	hr = WIN(((HRESULT (*)(COM, void *, const GUID *, void **))VT(cf, 3))(cf, NULL, &IID_IAPO, (void **)&a->apo));
	if (hr < 0) { fprintf(stderr, "d_apo: CreateInstance %08x\n", hr); return -1; }
	WIN(((HRESULT (*)(COM, const GUID *, void **))VT(a->apo, 0))(a->apo, &IID_IAPORT, (void **)&a->rt));
	WIN(((HRESULT (*)(COM, const GUID *, void **))VT(a->apo, 0))(a->apo, &IID_IAPOCFG, (void **)&a->cfg));

	a->dev = (Dev){ dv_vtbl, &a->ep }; a->coll = (Coll){ co_vtbl, &a->dev };
	INIT2 in = { sizeof(INIT2), CLSID_D_VR, &a->ep, &a->fx, NULL, &a->coll, 0, 0, MODE_DEFAULT, 0 };
	hr = WIN(((HRESULT (*)(COM, uint32_t, void *))VT(a->apo, 6))(a->apo, sizeof in, &in));
	if (hr < 0) { fprintf(stderr, "d_apo: Initialize %08x\n", hr); return -1; }

	a->fmt.vtbl = mt_vtbl;
	a->fmt.wfx = (WFX){ 0xFFFE, 2, 48000, 48000 * 8, 8, 32, 22, 32, 3, KSFMT_FLOAT };
	void *sup = NULL;
	WIN(((HRESULT (*)(COM, void *, void *, void **))VT(a->apo, 7))(a->apo, &a->fmt, &a->fmt, &sup));
	a->max = maxframes;
	a->in = aligned_alloc(64, maxframes * 8); a->out = aligned_alloc(64, maxframes * 8);
	memset(a->in, 0, maxframes * 8);
	ACD di = { 1, (uintptr_t)a->in, maxframes, &a->fmt, 0x41434453 }, dout = { 1, (uintptr_t)a->out, maxframes, &a->fmt, 0x41434453 };
	ACD *pdi = &di, *pdo = &dout;
	hr = WIN(((HRESULT (*)(COM, uint32_t, ACD **, uint32_t, ACD **))VT(a->cfg, 3))(a->cfg, 1, &pdi, 1, &pdo));
	if (hr < 0) { fprintf(stderr, "d_apo: LockForProcess %08x\n", hr); return -1; }
	a->ci = (ACP){ (uintptr_t)a->in, 0, 1, 0x41435052 }; a->co = (ACP){ (uintptr_t)a->out, 0, 1, 0x41435052 };
	a->pci = &a->ci; a->pco = &a->co;
	a->ok = 1;
	return 0;
}

/* process n interleaved stereo frames in a->in into a->out */
static void apo_process(Apo *a, uint32_t n)
{
	a->ci.valid = n; a->ci.flags = 1; a->co.valid = n; a->co.flags = 1;
	WIN(((void (*)(COM, uint32_t, ACP **, uint32_t, ACP **))VT(a->rt, 3))(a->rt, 1, &a->pci, 1, &a->pco));
	if (a->co.flags == 2) memset(a->out, 0, n * 8);
}

#ifdef D_APO_TEST
/* test: stdin float32 stereo -> stdout */
int main(int argc, char **argv)
{
	uint32_t period = argc > 1 ? atoi(argv[1]) : 480;
	if (getenv("D_APO_SWITCH")) {     /* profile-switch test: second instance while the first runs */
		Apo a, b; const char *pa = argv[2], *pb = getenv("D_APO_SWITCH");
		if (apo_open(&a, period, pa)) return 1;
		for (int i = 0; i < 50; i++) apo_process(&a, period);
		if (apo_open(&b, period, pb)) return 1;
		for (int i = 0; i < 50; i++) { apo_process(&a, period); apo_process(&b, period); }
		WIN(((HRESULT (*)(COM))VT(a.cfg, 4))(a.cfg));
		for (int i = 0; i < 50; i++) apo_process(&b, period);
		fprintf(stderr, "d_apo: switch test ok\n"); return 0;
	}
	Apo a; if (apo_open(&a, period, argc > 2 ? argv[2] : path_or("D_APO_PROPS", ".local/share/surface-apo/d-props.txt"))) return 1;
	size_t need = period * 8; unsigned long long blocks = 0;
	for (;;) {
		size_t got = fread(a.in, 1, need, stdin);
		if (got < need) { if (!got) break; memset((char *)a.in + got, 0, need - got); }
		apo_process(&a, period);
		fwrite(a.out, 1, need, stdout); blocks++;
		if (got < need) break;
	}
	fprintf(stderr, "d_apo: %llu blocks\n", blocks);
	return 0;
}
#else
/* ---------------------------------------------------------------- LADSPA */
typedef struct { unsigned long UniqueID; const char *Label; int Properties; const char *Name, *Maker, *Copyright; unsigned long PortCount;
	const int *PortDescriptors; const char *const *PortNames; const void *PortRangeHints; void *ImplementationData;
	void *(*instantiate)(const void *, unsigned long); void (*connect_port)(void *, unsigned long, float *); void (*activate)(void *);
	void (*run)(void *, unsigned long); void *run_adding, *set_gain; void (*deactivate)(void *); void (*cleanup)(void *); } LDesc;
#define MAXF 8192
#define MAXPROF 16
typedef struct {
	float *port[5];
	Apo *_Atomic cur, *_Atomic ready;     /* running instance; a new one waiting to be swapped in */
	char prof[MAXPROF][64]; int nprof, active, want, stop;
	pthread_t worker; pthread_mutex_t m; pthread_cond_t c;
	Apo *retire;
} Inst;

static const char *data_dir(void) { static char b[1024]; snprintf(b, sizeof b, "%s/.local/share/surface-apo", getenv("HOME") ? getenv("HOME") : ""); return b; }
static void props_path(Inst *p, int i, char *out, size_t n)
{
	if (p->nprof) snprintf(out, n, "%s/d-props-%s.txt", data_dir(), p->prof[i]);
	else snprintf(out, n, "%s", path_or("D_APO_PROPS", ".local/share/surface-apo/d-props.txt"));
}
static void *worker(void *arg)
{
	Inst *p = arg;
	pthread_mutex_lock(&p->m);
	while (!p->stop) {
		if (p->retire) { Apo *o = p->retire; p->retire = NULL; pthread_mutex_unlock(&p->m);
			WIN(((HRESULT (*)(COM))VT(o->cfg, 4))(o->cfg)); free(o->in); free(o->out); free(o); pthread_mutex_lock(&p->m); continue; }
		if (p->want != p->active && !atomic_load(&p->ready)) {
			int w = p->want; char pp[1200]; props_path(p, w, pp, sizeof pp);
			pthread_mutex_unlock(&p->m);
			Apo *a = calloc(1, sizeof *a);
			int ok = apo_open(a, MAXF, pp) == 0;
			pthread_mutex_lock(&p->m);
			if (ok) { atomic_store(&p->ready, a); fprintf(stderr, "d_apo: profile %s\n", p->nprof ? p->prof[w] : "default"); }
			else { free(a); fprintf(stderr, "d_apo: profile %d failed to start\n", w); }
			p->active = w;
			continue;
		}
		pthread_cond_wait(&p->c, &p->m);
	}
	pthread_mutex_unlock(&p->m);
	return NULL;
}
static void *inst(const void *d, unsigned long rate)
{
	(void)d; Inst *p = calloc(1, sizeof *p);
	pthread_mutex_init(&p->m, NULL); pthread_cond_init(&p->c, NULL);
	if (rate != 48000) { fprintf(stderr, "d_apo: rate %lu != 48000, passing audio through\n", rate); return p; }
	char fn[1200]; snprintf(fn, sizeof fn, "%s/d-profiles.txt", data_dir());
	FILE *f = fopen(fn, "r");
	if (f) { char l[64]; while (p->nprof < MAXPROF && fgets(l, sizeof l, f)) { l[strcspn(l, "\r\n")] = 0; if (*l) snprintf(p->prof[p->nprof++], 64, "%s", l); } fclose(f); }
	int start = 0;
	snprintf(fn, sizeof fn, "%s/.config/surface-apo/d-profile", getenv("HOME") ? getenv("HOME") : "");
	if ((f = fopen(fn, "r"))) { char l[64] = ""; if (fgets(l, sizeof l, f)) { l[strcspn(l, "\r\n")] = 0; for (int i = 0; i < p->nprof; i++) if (!strcmp(l, p->prof[i])) start = i; } fclose(f); }
	char pp[1200]; props_path(p, start, pp, sizeof pp);
	Apo *a = calloc(1, sizeof *a);
	if (apo_open(a, MAXF, pp)) { fprintf(stderr, "d_apo: could not start the D APO, passing audio through\n"); free(a); a = NULL; }
	else fprintf(stderr, "d_apo: profile %s\n", p->nprof ? p->prof[start] : "default");
	atomic_store(&p->cur, a); p->active = p->want = start;
	pthread_create(&p->worker, NULL, worker, p);
	return p;
}
static void conn(void *h, unsigned long i, float *d) { if (i < 5) ((Inst *)h)->port[i] = d; }
static void run(void *h, unsigned long n)
{
	Inst *p = h; float *il = p->port[0], *ir = p->port[1], *ol = p->port[2], *or_ = p->port[3];
	if (p->port[4] && p->nprof) {
		float v = *p->port[4]; int w = v < -0.5f ? -1 : (int)(v + 0.5f);   /* -1: keep the start profile */
		if (w >= 0 && w < p->nprof && w != p->want) { pthread_mutex_lock(&p->m); p->want = w; pthread_cond_signal(&p->c); pthread_mutex_unlock(&p->m); }
	}
	Apo *nw = atomic_exchange(&p->ready, NULL);
	if (nw) { Apo *old = atomic_exchange(&p->cur, nw);
		if (old) { pthread_mutex_lock(&p->m); p->retire = old; pthread_cond_signal(&p->c); pthread_mutex_unlock(&p->m); } }
	Apo *a = atomic_load(&p->cur);
	if (!a || !a->ok) { if (ol != il) memcpy(ol, il, n * 4); if (or_ != ir) memcpy(or_, ir, n * 4); return; }
	for (unsigned long off = 0; off < n;) {
		uint32_t k = (uint32_t)(n - off > MAXF ? MAXF : n - off);
		for (uint32_t i = 0; i < k; i++) { a->in[2 * i] = il[off + i]; a->in[2 * i + 1] = ir[off + i]; }
		apo_process(a, k);
		for (uint32_t i = 0; i < k; i++) { ol[off + i] = a->out[2 * i]; or_[off + i] = a->out[2 * i + 1]; }
		off += k;
	}
}
static void clean(void *h)
{
	Inst *p = h; pthread_mutex_lock(&p->m); p->stop = 1; pthread_cond_signal(&p->c); pthread_mutex_unlock(&p->m);
	/* never block PipeWire's main thread on the DLL: give the worker 2 s, then leave it */
	if (p->worker) { struct timespec ts; clock_gettime(CLOCK_REALTIME, &ts); ts.tv_sec += 2;
		if (pthread_timedjoin_np(p->worker, NULL, &ts)) { pthread_detach(p->worker); return; } }
	free(h);
}
static const int pd[5] = { 0x9, 0x9, 0xa, 0xa, 0x5 };
static const char *const pn[5] = { "In L", "In R", "Out L", "Out R", "profile" };
static const struct { int h; float lo, hi; } ph[5] = { [4] = { 0x3 | 0x40, -1, 15 } };
static const LDesc desc = { 0x5a7f02, "d_apo", 0, "D speaker APO (your own DLL)", "local", "local",
	5, pd, pn, ph, NULL, inst, conn, NULL, run, NULL, NULL, NULL, clean };
const LDesc *ladspa_descriptor(unsigned long i) { return i == 0 ? &desc : NULL; }
#endif
