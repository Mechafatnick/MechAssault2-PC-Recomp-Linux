/* hlsltest file.hlsl entry profile [out.dxbc] [NAME=VALUE ...] */
#include <windows.h>
#include <d3dcommon.h>
#include <d3dcompiler.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
int main(int c, char **v)
{
    static char b[1 << 20]; D3D_SHADER_MACRO m[32] = {0}; ID3DBlob *o = 0, *e = 0; int i, k = 0;
    FILE *f = fopen(v[1], "rb"); size_t n = fread(b, 1, sizeof b, f); struct timespec t0, t1;
    for (i = 5; i < c; i++) { char *q = strchr(v[i], '='); *q = 0; m[k].Name = v[i]; m[k++].Definition = q + 1; }
    clock_gettime(CLOCK_MONOTONIC, &t0);
    HRESULT hr = D3DCompile(b, n, v[1], m, 0, v[2], v[3], 0, 0, &o, &e);
    clock_gettime(CLOCK_MONOTONIC, &t1);
    printf("%s %s: hr=%08x size=%zu  %.0f ms\n", v[2], v[3], (unsigned)hr, o ? (size_t)ID3D10Blob_GetBufferSize(o) : 0,
           (t1.tv_sec - t0.tv_sec) * 1e3 + (t1.tv_nsec - t0.tv_nsec) / 1e6);
    if (e) printf("%.3000s\n", (char *)ID3D10Blob_GetBufferPointer(e));
    if (o && c > 4 && strcmp(v[4], "-")) { f = fopen(v[4], "wb"); fwrite(ID3D10Blob_GetBufferPointer(o), 1, ID3D10Blob_GetBufferSize(o), f); fclose(f); }
    return hr < 0;
}
