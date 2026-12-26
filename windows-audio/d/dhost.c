/*
 * dhost: run the user's own D speaker APO (DAPOVR.dll) under Wine on ARM64.
 * Reads float32 stereo 48 kHz frames on stdin, writes processed frames to stdout.
 *
 *   wine dhost.exe <DAPOVR.dll> <props.txt> [period]
 *
 * props.txt: one line per endpoint FX property: "<pid> u32 <value>" or "<pid> blob <hex>"
 * for PROPERTYKEY {f112024a-fe30-42a8-80ab-8dd825a06f78},pid (the values Windows wrote).
 */
#define COBJMACROS
#define INITGUID
#include <windows.h>
#include <objbase.h>
#include <propsys.h>
#include <mmdeviceapi.h>
#include <mmreg.h>
#include <ks.h>
#include <ksmedia.h>
#include <stdio.h>
#include <stdlib.h>
#include <fcntl.h>
#include <io.h>

/* ---- APO ABI (audioenginebaseapo.h is not in Wine) ---- */
typedef struct { GUID guidFormatType; UINT32 dwSamplesPerFrame, dwBytesPerSampleContainer, dwValidBitsPerSample; FLOAT fFramesPerSecond; DWORD dwChannelMask; } UNCOMPRESSEDAUDIOFORMAT;
typedef struct IAudioMediaType IAudioMediaType;
typedef struct {
	HRESULT (WINAPI *QueryInterface)(IAudioMediaType *, REFIID, void **);
	ULONG (WINAPI *AddRef)(IAudioMediaType *);
	ULONG (WINAPI *Release)(IAudioMediaType *);
	HRESULT (WINAPI *IsCompressedFormat)(IAudioMediaType *, BOOL *);
	HRESULT (WINAPI *IsEqual)(IAudioMediaType *, IAudioMediaType *, DWORD *);
	const WAVEFORMATEX *(WINAPI *GetAudioFormat)(IAudioMediaType *);
	HRESULT (WINAPI *GetUncompressedAudioFormat)(IAudioMediaType *, UNCOMPRESSEDAUDIOFORMAT *);
} IAudioMediaTypeVtbl;
struct IAudioMediaType { const IAudioMediaTypeVtbl *lpVtbl; WAVEFORMATEXTENSIBLE wfx; LONG ref; };

typedef struct { UINT_PTR pBuffer; UINT32 u32ValidFrameCount; UINT32 u32BufferFlags; UINT32 u32Signature; } APO_CONNECTION_PROPERTY;
typedef struct { UINT32 Type; UINT_PTR pBuffer; UINT32 u32MaxFrameCount; IAudioMediaType *pFormat; UINT32 u32Signature; } APO_CONNECTION_DESCRIPTOR;
#define SIG_ACDS 0x41434453u
#define SIG_ACPR 0x41435052u

typedef struct { UINT32 cbSize; CLSID clsid; } APOInitBaseStruct;
typedef struct {
	APOInitBaseStruct APOInit;
	IPropertyStore *pAPOEndpointProperties, *pAPOSystemEffectsProperties;
	void *pReserved;
	IMMDeviceCollection *pDeviceCollection;
	UINT nSoftwareIoDeviceInCollection, nSoftwareIoConnectorIndex;
	GUID AudioProcessingMode;
	BOOL InitializeForDiscoveryOnly;
} APOInitSystemEffects2;

typedef struct IApo IApo; /* IAudioProcessingObject */
typedef struct {
	HRESULT (WINAPI *QueryInterface)(IApo *, REFIID, void **);
	ULONG (WINAPI *AddRef)(IApo *);
	ULONG (WINAPI *Release)(IApo *);
	HRESULT (WINAPI *Reset)(IApo *);
	HRESULT (WINAPI *GetLatency)(IApo *, LONGLONG *);
	HRESULT (WINAPI *GetRegistrationProperties)(IApo *, void **);
	HRESULT (WINAPI *Initialize)(IApo *, UINT32, BYTE *);
	HRESULT (WINAPI *IsInputFormatSupported)(IApo *, IAudioMediaType *, IAudioMediaType *, IAudioMediaType **);
	HRESULT (WINAPI *IsOutputFormatSupported)(IApo *, IAudioMediaType *, IAudioMediaType *, IAudioMediaType **);
	HRESULT (WINAPI *GetInputChannelCount)(IApo *, UINT32 *);
} IApoVtbl;
struct IApo { const IApoVtbl *lpVtbl; };
typedef struct IApoCfg IApoCfg;
typedef struct {
	HRESULT (WINAPI *QueryInterface)(IApoCfg *, REFIID, void **);
	ULONG (WINAPI *AddRef)(IApoCfg *);
	ULONG (WINAPI *Release)(IApoCfg *);
	HRESULT (WINAPI *LockForProcess)(IApoCfg *, UINT32, APO_CONNECTION_DESCRIPTOR **, UINT32, APO_CONNECTION_DESCRIPTOR **);
	HRESULT (WINAPI *UnlockForProcess)(IApoCfg *);
} IApoCfgVtbl;
struct IApoCfg { const IApoCfgVtbl *lpVtbl; };
typedef struct IApoRT IApoRT;
typedef struct {
	HRESULT (WINAPI *QueryInterface)(IApoRT *, REFIID, void **);
	ULONG (WINAPI *AddRef)(IApoRT *);
	ULONG (WINAPI *Release)(IApoRT *);
	void (WINAPI *APOProcess)(IApoRT *, UINT32, APO_CONNECTION_PROPERTY **, UINT32, APO_CONNECTION_PROPERTY **);
	UINT32 (WINAPI *CalcInputFrames)(IApoRT *, UINT32);
	UINT32 (WINAPI *CalcOutputFrames)(IApoRT *, UINT32);
} IApoRTVtbl;
struct IApoRT { const IApoRTVtbl *lpVtbl; };

static const GUID IID_IAPO = { 0xFD7F2B29, 0x24D0, 0x4b5c, { 0xB1, 0x77, 0x59, 0x2C, 0x39, 0xF9, 0xCA, 0x10 } };
static const GUID IID_IAPORT = { 0x9E1D6A6D, 0xDDBC, 0x4E95, { 0xA4, 0xC7, 0xAD, 0x64, 0xBA, 0x37, 0x84, 0x6C } };
static const GUID IID_IAPOCFG = { 0x0E5ED805, 0xABA6, 0x49c3, { 0x8F, 0x9A, 0x2B, 0x8C, 0x88, 0x9C, 0x4F, 0xA8 } };
static const GUID CLSID_D_VR = { 0xE77F483A, 0xE3A7, 0x4647, { 0xB3, 0xAB, 0x51, 0xFD, 0x99, 0x0F, 0x55, 0xBA } };
static const GUID FX_FMTID = { 0xf112024a, 0xfe30, 0x42a8, { 0x80, 0xab, 0x8d, 0xd8, 0x25, 0xa0, 0x6f, 0x78 } };
static const GUID AUDIO_EP_FMTID = { 0x1da5d803, 0xd492, 0x4edd, { 0x8c, 0x23, 0xe0, 0xc0, 0xff, 0xee, 0x7f, 0x0e } };
static const GUID MODE_DEFAULT = { 0xc18e2f7e, 0x933d, 0x4965, { 0xb7, 0xd1, 0x1e, 0xef, 0x22, 0x8d, 0x2a, 0xf3 } };
static const GUID KSFMT_FLOAT = { 0x00000003, 0x0000, 0x0010, { 0x80, 0x00, 0x00, 0xaa, 0x00, 0x38, 0x9b, 0x71 } };

static int verbose = 1;
static const char *wine_dbgstr_guid(const GUID *g)
{
	static char b[4][64]; static int i; char *s = b[i++ & 3];
	snprintf(s, 64, "{%08lx-%04x-%04x-%02x%02x-%02x%02x%02x%02x%02x%02x}", (unsigned long)g->Data1, g->Data2, g->Data3,
		 g->Data4[0], g->Data4[1], g->Data4[2], g->Data4[3], g->Data4[4], g->Data4[5], g->Data4[6], g->Data4[7]);
	return s;
}
#define LOG(...) do { if (verbose) { fprintf(stderr, "dhost: " __VA_ARGS__); fflush(stderr); } } while (0)

/* ---- IAudioMediaType ---- */
static HRESULT WINAPI mt_qi(IAudioMediaType *t, REFIID r, void **o) { (void)r; *o = t; t->lpVtbl->AddRef(t); return S_OK; }
static ULONG WINAPI mt_addref(IAudioMediaType *t) { return InterlockedIncrement(&t->ref); }
static ULONG WINAPI mt_release(IAudioMediaType *t) { return InterlockedDecrement(&t->ref); }
static HRESULT WINAPI mt_iscomp(IAudioMediaType *t, BOOL *b) { (void)t; *b = FALSE; return S_OK; }
static HRESULT WINAPI mt_iseq(IAudioMediaType *t, IAudioMediaType *o, DWORD *f) { (void)t; (void)o; *f = 0xf; return S_OK; }
static const WAVEFORMATEX *WINAPI mt_get(IAudioMediaType *t) { return &t->wfx.Format; }
static HRESULT WINAPI mt_unc(IAudioMediaType *t, UNCOMPRESSEDAUDIOFORMAT *u)
{
	u->guidFormatType = KSFMT_FLOAT; u->dwSamplesPerFrame = 2; u->dwBytesPerSampleContainer = 4;
	u->dwValidBitsPerSample = 32; u->fFramesPerSecond = 48000.0f; u->dwChannelMask = t->wfx.dwChannelMask;
	return S_OK;
}
static const IAudioMediaTypeVtbl mt_vtbl = { mt_qi, mt_addref, mt_release, mt_iscomp, mt_iseq, mt_get, mt_unc };
static IAudioMediaType *mt_new(void)
{
	IAudioMediaType *t = calloc(1, sizeof *t);
	t->lpVtbl = &mt_vtbl; t->ref = 1;
	WAVEFORMATEXTENSIBLE *w = &t->wfx;
	w->Format.wFormatTag = WAVE_FORMAT_EXTENSIBLE; w->Format.nChannels = 2; w->Format.nSamplesPerSec = 48000;
	w->Format.wBitsPerSample = 32; w->Format.nBlockAlign = 8; w->Format.nAvgBytesPerSec = 48000 * 8;
	w->Format.cbSize = 22; w->Samples.wValidBitsPerSample = 32; w->dwChannelMask = 3; w->SubFormat = KSFMT_FLOAT;
	return t;
}

/* ---- IPropertyStore ---- */
#define MAXP 128
typedef struct { IPropertyStore iface; LONG ref; int n; PROPERTYKEY key[MAXP]; PROPVARIANT val[MAXP]; } Store;
static HRESULT WINAPI ps_qi(IPropertyStore *s, REFIID r, void **o)
{
	if (IsEqualIID(r, &IID_IUnknown) || IsEqualIID(r, &IID_IPropertyStore)) { *o = s; IPropertyStore_AddRef(s); return S_OK; }
	*o = NULL; return E_NOINTERFACE;
}
static ULONG WINAPI ps_addref(IPropertyStore *s) { return InterlockedIncrement(&((Store *)s)->ref); }
static ULONG WINAPI ps_release(IPropertyStore *s) { return InterlockedDecrement(&((Store *)s)->ref); }
static HRESULT WINAPI ps_count(IPropertyStore *s, DWORD *c) { *c = ((Store *)s)->n; return S_OK; }
static HRESULT WINAPI ps_getat(IPropertyStore *s, DWORD i, PROPERTYKEY *k)
{
	Store *p = (Store *)s; if (i >= (DWORD)p->n) return E_INVALIDARG; *k = p->key[i]; return S_OK;
}
static HRESULT WINAPI ps_getval(IPropertyStore *s, REFPROPERTYKEY k, PROPVARIANT *v)
{
	Store *p = (Store *)s;
	for (int i = 0; i < p->n; i++)
		if (IsEqualGUID(&p->key[i].fmtid, &k->fmtid) && p->key[i].pid == k->pid) {
			*v = p->val[i];
			if (v->vt == VT_LPWSTR) {
				size_t n = (wcslen(p->val[i].pwszVal) + 1) * sizeof(WCHAR);
				v->pwszVal = CoTaskMemAlloc(n); memcpy(v->pwszVal, p->val[i].pwszVal, n);
			}
			if (v->vt == VT_BLOB) {
				v->blob.pBlobData = CoTaskMemAlloc(p->val[i].blob.cbSize);
				memcpy(v->blob.pBlobData, p->val[i].blob.pBlobData, p->val[i].blob.cbSize);
			}
			return S_OK;
		}
	if (verbose > 1) LOG("GetValue miss %s,%lu\n", wine_dbgstr_guid(&k->fmtid), k->pid);
	PropVariantInit(v);
	return S_OK;
}
static HRESULT WINAPI ps_setval(IPropertyStore *s, REFPROPERTYKEY k, REFPROPVARIANT v) { (void)s; (void)k; (void)v; return S_OK; }
static HRESULT WINAPI ps_commit(IPropertyStore *s) { (void)s; return S_OK; }
static const IPropertyStoreVtbl ps_vtbl = { ps_qi, ps_addref, ps_release, ps_count, ps_getat, ps_getval, ps_setval, ps_commit };
static Store *store_new(void) { Store *s = calloc(1, sizeof *s); s->iface.lpVtbl = &ps_vtbl; s->ref = 1; return s; }
static void store_u32(Store *s, const GUID *f, DWORD pid, VARTYPE vt, DWORD v)
{
	s->key[s->n].fmtid = *f; s->key[s->n].pid = pid; PropVariantInit(&s->val[s->n]);
	s->val[s->n].vt = vt; s->val[s->n].ulVal = v; s->n++;
}
static void store_blob(Store *s, const GUID *f, DWORD pid, BYTE *d, ULONG n)
{
	s->key[s->n].fmtid = *f; s->key[s->n].pid = pid; PropVariantInit(&s->val[s->n]);
	s->val[s->n].vt = VT_BLOB; s->val[s->n].blob.cbSize = n; s->val[s->n].blob.pBlobData = d; s->n++;
}

static void store_str(Store *s, const GUID *f, DWORD pid, const WCHAR *str)
{
	s->key[s->n].fmtid = *f; s->key[s->n].pid = pid; PropVariantInit(&s->val[s->n]);
	s->val[s->n].vt = VT_LPWSTR; s->val[s->n].pwszVal = (WCHAR *)str; s->n++;
}

/* ---- IMMDevice / IMMDeviceCollection ---- */
typedef struct { IMMDevice iface; IPropertyStore *props; } Dev;
static HRESULT WINAPI dv_qi(IMMDevice *d, REFIID r, void **o)
{
	if (IsEqualIID(r, &IID_IUnknown) || IsEqualIID(r, &IID_IMMDevice)) { *o = d; return S_OK; }
	*o = NULL; return E_NOINTERFACE;
}
static ULONG WINAPI dv_addref(IMMDevice *d) { (void)d; return 2; }
static ULONG WINAPI dv_release(IMMDevice *d) { (void)d; return 1; }
static HRESULT WINAPI dv_activate(IMMDevice *d, REFIID r, DWORD c, PROPVARIANT *p, void **o)
{ (void)d; (void)c; (void)p; LOG("IMMDevice::Activate %s refused\n", wine_dbgstr_guid(r)); *o = NULL; return E_NOINTERFACE; }
static HRESULT WINAPI dv_open(IMMDevice *d, DWORD a, IPropertyStore **o) { (void)a; *o = ((Dev *)d)->props; IPropertyStore_AddRef(*o); return S_OK; }
static HRESULT WINAPI dv_getid(IMMDevice *d, LPWSTR *id)
{
	(void)d; static const WCHAR s[] = L"{0.0.0.00000000}.{0c9ffa63-37f7-41e7-bbab-297d61dd14a8}";
	*id = CoTaskMemAlloc(sizeof s); memcpy(*id, s, sizeof s); return S_OK;
}
static HRESULT WINAPI dv_state(IMMDevice *d, DWORD *s) { (void)d; *s = DEVICE_STATE_ACTIVE; return S_OK; }
static const IMMDeviceVtbl dv_vtbl = { dv_qi, dv_addref, dv_release, dv_activate, dv_open, dv_getid, dv_state };
typedef struct { IMMDeviceCollection iface; Dev *dev; } Coll;
static HRESULT WINAPI co_qi(IMMDeviceCollection *c, REFIID r, void **o)
{
	if (IsEqualIID(r, &IID_IUnknown) || IsEqualIID(r, &IID_IMMDeviceCollection)) { *o = c; return S_OK; }
	*o = NULL; return E_NOINTERFACE;
}
static ULONG WINAPI co_addref(IMMDeviceCollection *c) { (void)c; return 2; }
static ULONG WINAPI co_release(IMMDeviceCollection *c) { (void)c; return 1; }
static HRESULT WINAPI co_count(IMMDeviceCollection *c, UINT *n) { (void)c; *n = 1; return S_OK; }
static HRESULT WINAPI co_item(IMMDeviceCollection *c, UINT i, IMMDevice **d)
{ if (i) return E_INVALIDARG; *d = &((Coll *)c)->dev->iface; return S_OK; }
static const IMMDeviceCollectionVtbl co_vtbl = { co_qi, co_addref, co_release, co_count, co_item };

static int hexval(int c) { return c >= 'a' ? c - 'a' + 10 : c >= 'A' ? c - 'A' + 10 : c - '0'; }

int main(int argc, char **argv)
{
	if (argc < 3) { fprintf(stderr, "usage: dhost DAPOVR.dll props.txt [period]\n"); return 2; }
	UINT32 period = argc > 3 ? atoi(argv[3]) : 480;
	if (getenv("DHOST_QUIET")) verbose = 0;
	if (getenv("DHOST_DEBUG")) verbose = 2;
	_setmode(_fileno(stdin), _O_BINARY); _setmode(_fileno(stdout), _O_BINARY);
	CoInitializeEx(NULL, COINIT_MULTITHREADED);

	Store *ep = store_new(), *fx = store_new();
	store_u32(ep, &AUDIO_EP_FMTID, 0, VT_UI4, 1 /* Speakers */);
	store_str(ep, &AUDIO_EP_FMTID, 4, L"{0c9ffa63-37f7-41e7-bbab-297d61dd14a8}"); /* PKEY_AudioEndpoint_GUID */
	FILE *pf = fopen(argv[2], "r");
	if (!pf) { LOG("cannot open %s\n", argv[2]); return 1; }
	char line[8192]; int np = 0;
	while (fgets(line, sizeof line, pf)) {
		unsigned pid; char type[16], val[8000];
		if (sscanf(line, "%u %15s %7999s", &pid, type, val) != 3) continue;
		if (!strcmp(type, "u32") || !strcmp(type, "i4")) {
			DWORD v = (DWORD)strtoul(val, NULL, 0);
			VARTYPE vt = !strcmp(type, "i4") ? VT_I4 : VT_UI4;
			store_u32(fx, &FX_FMTID, pid, vt, v); store_u32(ep, &FX_FMTID, pid, vt, v);
		} else if (!strcmp(type, "blob")) {
			ULONG n = strlen(val) / 2; BYTE *d = malloc(n);
			for (ULONG i = 0; i < n; i++) d[i] = hexval(val[2 * i]) << 4 | hexval(val[2 * i + 1]);
			store_blob(fx, &FX_FMTID, pid, d, n); store_blob(ep, &FX_FMTID, pid, d, n);
		}
		np++;
	}
	fclose(pf);
	LOG("%d properties\n", np);

	HMODULE m = LoadLibraryA(argv[1]);
	if (!m) { LOG("LoadLibrary failed %lu\n", GetLastError()); return 1; }
	HRESULT (WINAPI *gco)(REFCLSID, REFIID, void **) = (void *)GetProcAddress(m, "DllGetClassObject");
	IClassFactory *cf; HRESULT hr = gco(&CLSID_D_VR, &IID_IClassFactory, (void **)&cf);
	if (FAILED(hr)) { LOG("DllGetClassObject %08lx\n", hr); return 1; }
	IApo *apo; hr = IClassFactory_CreateInstance(cf, NULL, &IID_IAPO, (void **)&apo);
	if (FAILED(hr)) { LOG("CreateInstance %08lx\n", hr); return 1; }
	IApoRT *rt; IApoCfg *cfg;
	apo->lpVtbl->QueryInterface(apo, &IID_IAPORT, (void **)&rt);
	apo->lpVtbl->QueryInterface(apo, &IID_IAPOCFG, (void **)&cfg);
	LOG("APO created rt=%p cfg=%p\n", (void *)rt, (void *)cfg);

	Dev dev = { { &dv_vtbl }, &ep->iface };
	Coll coll = { { &co_vtbl }, &dev };
	APOInitSystemEffects2 init = { 0 };
	init.APOInit.cbSize = sizeof init; init.APOInit.clsid = CLSID_D_VR;
	init.pAPOEndpointProperties = &ep->iface; init.pAPOSystemEffectsProperties = &fx->iface;
	init.pDeviceCollection = &coll.iface; init.nSoftwareIoDeviceInCollection = 0; init.nSoftwareIoConnectorIndex = 0;
	init.AudioProcessingMode = MODE_DEFAULT; init.InitializeForDiscoveryOnly = FALSE;
	hr = apo->lpVtbl->Initialize(apo, sizeof init, (BYTE *)&init);
	LOG("Initialize(size %u) = %08lx\n", (unsigned)sizeof init, hr);
	if (FAILED(hr)) return 1;

	IAudioMediaType *fmt = mt_new(), *sup = NULL;
	hr = apo->lpVtbl->IsInputFormatSupported(apo, fmt, fmt, &sup);
	LOG("IsInputFormatSupported = %08lx\n", hr);
	float *in = _aligned_malloc(period * 8, 64), *out = _aligned_malloc(period * 8, 64);
	APO_CONNECTION_DESCRIPTOR di = { 1, (UINT_PTR)in, period, fmt, SIG_ACDS }, dout = { 1, (UINT_PTR)out, period, fmt, SIG_ACDS };
	APO_CONNECTION_DESCRIPTOR *pdi = &di, *pdo = &dout;
	hr = cfg->lpVtbl->LockForProcess(cfg, 1, &pdi, 1, &pdo);
	LOG("LockForProcess(%u) = %08lx\n", period, hr);
	if (FAILED(hr)) return 1;
	LONGLONG lat = 0; apo->lpVtbl->GetLatency(apo, &lat);
	LOG("latency %lld00 ns; processing\n", lat);

	APO_CONNECTION_PROPERTY ci = { (UINT_PTR)in, period, 1, SIG_ACPR }, co = { (UINT_PTR)out, period, 1, SIG_ACPR };
	APO_CONNECTION_PROPERTY *pci = &ci, *pco = &co;
	size_t need = period * 8;
	unsigned long long blocks = 0;
	for (;;) {
		size_t got = 0;
		while (got < need) { size_t r = fread((char *)in + got, 1, need - got, stdin); if (!r) break; got += r; }
		if (got < need) { if (!got) break; memset((char *)in + got, 0, need - got); }
		ci.u32ValidFrameCount = period; ci.u32BufferFlags = 1; co.u32BufferFlags = 1;
		rt->lpVtbl->APOProcess(rt, 1, &pci, 1, &pco);
		if (co.u32BufferFlags == 2) memset(out, 0, need); /* silent */
		fwrite(out, 1, need, stdout);
		if (++blocks == 1) LOG("first block out flags %u\n", co.u32BufferFlags);
		if (got < need) break;
	}
	fflush(stdout);
	cfg->lpVtbl->UnlockForProcess(cfg);
	LOG("done, %llu blocks\n", blocks);
	return 0;
}
