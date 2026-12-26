/* Stub for the two audioeng.dll exports DAPOVR.dll imports. */
#include <windows.h>
#include <malloc.h>
HRESULT WINAPI AERT_Allocate(SIZE_T size, void **p) { *p = _aligned_malloc(size ? size : 1, 64); if (*p) memset(*p, 0, size); return *p ? S_OK : E_OUTOFMEMORY; }
HRESULT WINAPI AERT_Free(void *p) { _aligned_free(p); return S_OK; }
