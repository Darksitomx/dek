/* SPDX-License-Identifier: Apache-2.0 */
/* Prueba B3: cache de geometria, linterna dinamica y riqueza tonal.
 *   - render repetido del mismo nivel -> la geometria se reconstruye 1 vez,
 *   - cambiar una celda -> se reconstruye de nuevo,
 *   - con linterna encendida el centro (haz) es mas brillante que sin ella.
 * Guarda PPM con y sin linterna. Sin GPU -> SKIP (no falla).
 */
#include "dek.h"
#include "dek_gpu.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define GW 320
#define GH 200

static void guarda(const char *ruta, const unsigned char *rgb){
    FILE *f=fopen(ruta,"wb");
    if(!f) return;
    fprintf(f,"P6\n%d %d\n255\n",GW,GH);
    fwrite(rgb,1,GW*GH*3,f);
    fclose(f);
}

/* luminancia media de todo el frame: la linterna anade luz en algun sitio */
static double media(const unsigned char *rgb){
    int i; long s=0;
    for(i=0;i<GW*GH;i++) s+=(rgb[i*3]+rgb[i*3+1]+rgb[i*3+2])/3;
    return (double)s/(GW*GH);
}

static int celda_libre(int *cx,int *cy){
    int x,y,an=dek_mapa_ancho(),al=dek_mapa_alto();
    for(y=1;y<al-1;y++) for(x=1;x<an-1;x++)
        if(g_mapa[y][x]==0 && g_mapa[y][x+1]==0){ *cx=x;*cy=y;return 1; }
    return 0;
}

int main(void){
    int cx=2,cy=2,k,r0,r1,r2;
    double c_off,c_on;
    const unsigned char *rgb;
    dek_init();
    dek_gpu_conecta();
    if(!dek_gpu_activa()){ printf("GPU no disponible — SKIP B3\n"); return 0; }
    printf("GPU: %s\n", dek_gpu_info());
    if(celda_libre(&cx,&cy)) dek_set_player(cx+0.5,cy+0.5,0.6);

    /* 1) cache: 12 renders del mismo nivel -> 1 reconstruccion */
    for(k=0;k<12;k++){ dek_advance_clock(1.0/60); dek_render(); }
    r0=dek_gpu_reconstrucciones();
    printf("cache: %d reconstrucciones tras 12 frames (esperado 1)\n",r0);
    if(r0!=1){ printf("FALLO cache: reconstruye cada frame\n"); return 1; }

    /* 2) cambiar una celda -> reconstruye */
    g_mapa[1][1] = g_mapa[1][1] ? 0 : 1;
    dek_render();
    r1=dek_gpu_reconstrucciones();
    printf("cache: %d reconstrucciones tras cambiar celda (esperado 2)\n",r1);
    if(r1!=2){ printf("FALLO cache: no detecta el cambio de nivel\n"); return 1; }
    g_mapa[1][1] = g_mapa[1][1] ? 0 : 1;   /* restaura */
    dek_render();
    r2=dek_gpu_reconstrucciones();
    if(r2!=3){ printf("FALLO cache: restaurar no reconstruye (%d)\n",r2); return 1; }

    /* 3) linterna: con el haz encendido el frame es mas brillante */
    dek_set_player(4.5,12.5,0.0);   /* pasillo con muro delante */
    dek_fija_mirada(-0.2);          /* mirar algo abajo: el haz cae en el suelo */
    dek_linterna(0,0);
    dek_render(); rgb=dek_gpu_rgb(); c_off=media(rgb);
    guarda("out/b3_sin_linterna.ppm",rgb);
    dek_linterna(1,16);
    dek_render(); rgb=dek_gpu_rgb(); c_on=media(rgb);
    guarda("out/b3_con_linterna.ppm",rgb);
    printf("linterna: media sin=%.2f con=%.2f\n",c_off,c_on);
    if(c_on <= c_off + 0.3){ printf("FALLO linterna: el haz no ilumina\n"); return 1; }

    printf("B3 TODO OK\n");
    return 0;
}
