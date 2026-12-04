/* SPDX-License-Identifier: Apache-2.0 */
/* ============================================================
   DEK — paquete .dekn (v8.3)
   Un .dekn es un zip sin compresion (o con deflate) con:
       nivel.json        el mapa (lo lee dek_nivel.c)
       manifiesto.json   componentes y params para el editor
       programa.dks      fuente DekScript
       programa.dksc     bytecode
   Aqui solo se extrae lo necesario; el zip se lee con zlib, que ya
   estaba enlazado para los PNG.
   ============================================================ */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <zlib.h>
#include "dek.h"

#define PAQ_MAX 1024 * 1024

/* lee el directorio central del zip y extrae un miembro a memoria */
static unsigned char *zip_extrae(const unsigned char *zip, size_t n,
                                 const char *busca, size_t *tam)
{
    /* localizar el fin del directorio central */
    size_t i;
    long eocd = -1;
    *tam = 0;
    for (i = (n > 65557 ? n - 65557 : 0); i + 22 <= n; i++)
        if (zip[i] == 'P' && zip[i+1] == 'K' && zip[i+2] == 5 && zip[i+3] == 6)
            eocd = (long)i;
    if (eocd < 0) return 0;
    {
        unsigned nent = (unsigned)(zip[eocd+10] | (zip[eocd+11] << 8));
        unsigned long off = (unsigned long)(zip[eocd+16] | (zip[eocd+17] << 8) |
                                            (zip[eocd+18] << 16) | ((unsigned long)zip[eocd+19] << 24));
        unsigned k;
        size_t p = off;
        for (k = 0; k < nent && p + 46 <= n; k++) {
            unsigned nlen = (unsigned)(zip[p+28] | (zip[p+29] << 8));
            unsigned elen = (unsigned)(zip[p+30] | (zip[p+31] << 8));
            unsigned clen = (unsigned)(zip[p+32] | (zip[p+33] << 8));
            unsigned metodo = (unsigned)(zip[p+10] | (zip[p+11] << 8));
            unsigned long csize = (unsigned long)(zip[p+20] | (zip[p+21] << 8) |
                                                  (zip[p+22] << 16) | ((unsigned long)zip[p+23] << 24));
            unsigned long lho = (unsigned long)(zip[p+42] | (zip[p+43] << 8) |
                                                (zip[p+44] << 16) | ((unsigned long)zip[p+45] << 24));
            const char *nom = (const char *)zip + p + 46;
            if (nlen == strlen(busca) && !memcmp(nom, busca, nlen)) {
                /* cabecera local para saber donde empiezan los datos */
                unsigned lnlen = (unsigned)(zip[lho+26] | (zip[lho+27] << 8));
                unsigned lelen = (unsigned)(zip[lho+28] | (zip[lho+29] << 8));
                size_t ini = lho + 30 + lnlen + lelen;
                if (ini + csize > n) return 0;
                if (metodo == 0) {
                    unsigned char *r = (unsigned char *)malloc(csize + 1);
                    if (!r) return 0;
                    memcpy(r, zip + ini, csize);
                    r[csize] = 0;
                    *tam = csize;
                    return r;
                } else if (metodo == 8) {
                    /* deflate crudo (-MAX_WBITS) */
                    z_stream zs;
                    unsigned char *r = (unsigned char *)malloc(PAQ_MAX);
                    int rc;
                    if (!r) return 0;
                    memset(&zs, 0, sizeof zs);
                    if (inflateInit2(&zs, -MAX_WBITS) != Z_OK) { free(r); return 0; }
                    zs.next_in = (Bytef *)(zip + ini);
                    zs.avail_in = (uInt)csize;
                    zs.next_out = r;
                    zs.avail_out = PAQ_MAX;
                    rc = inflate(&zs, Z_FINISH);
                    inflateEnd(&zs);
                    if (rc != Z_STREAM_END && rc != Z_OK) { free(r); return 0; }
                    *tam = (size_t)zs.total_out;
                    r[*tam] = 0;
                    return r;
                }
                return 0;
            }
            p += 46 + nlen + elen + clen;
        }
    }
    return 0;
}

/* escribe un fichero suelto en /tmp o en el sitio que se le diga */
static int vuelca(const char *ruta, const unsigned char *d, size_t n)
{
    FILE *f = fopen(ruta, "wb");
    if (!f) return 0;
    fwrite(d, 1, n, f);
    fclose(f);
    return 1;
}

int dek_paquete_carga(const char *ruta)
{
    FILE *f = fopen(ruta, "rb");
    unsigned char *zip;
    size_t n, tam = 0;
    unsigned char *nivel;
    int ok;

    if (!f) return 0;
    zip = (unsigned char *)malloc(PAQ_MAX);
    if (!zip) { fclose(f); return 0; }
    n = fread(zip, 1, PAQ_MAX, f);
    fclose(f);
    if (n < 22) { free(zip); return 0; }

    if (!(zip[0] == 'P' && zip[1] == 'K')) {
        /* no es un zip: se trata como nivel.json suelto */
        free(zip);
        return dek_nivel_carga(ruta);
    }

    nivel = zip_extrae(zip, n, "nivel.json", &tam);
    if (!nivel) { free(zip); return 0; }

    /* el cargador de nivel trabaja sobre un fichero: se vuelca temporal */
    {
        char tmp[] = "/tmp/dek-nivel-XXXXXX.json";
        ok = 0;
        if (vuelca("/tmp/dekn-nivel.json", nivel, tam))
            ok = dek_nivel_carga("/tmp/dekn-nivel.json");
        remove("/tmp/dekn-nivel.json");
        (void)tmp;
    }
    free(nivel);
    free(zip);
    return ok;
}
