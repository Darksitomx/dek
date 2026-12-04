/* SPDX-License-Identifier: Apache-2.0 */
/* Prueba headless del backend GPU: inicializa EGL/GLES2, dibuja el nivel
 * desde varias camaras y comprueba que el frame es una imagen 3D real
 * (variacion, zonas claras y oscuras, estructura). Guarda un PPM para
 * inspeccion visual. Si no hay GPU, marca SKIP y no falla (CI sin GPU).
 *
 * Uso: gpu_test [--ppm ruta]   (por defecto out/gpu.ppm)
 */
#include "dek.h"
#include "dek_gpu.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define GW 320
#define GH 200

/* busca una celda libre con espacio alrededor para colocar la camara */
static int celda_libre(int *cx, int *cy){
    int x,y,an=dek_mapa_ancho(),al=dek_mapa_alto();
    for(y=1;y<al-1;y++) for(x=1;x<an-1;x++){
        if(g_mapa[y][x]==0 && g_mapa[y][x+1]==0 && g_mapa[y+1][x]==0){
            *cx=x; *cy=y; return 1;
        }
    }
    return 0;
}

static void stats(const unsigned char *rgb, int n, int *mn, int *mx, double *mean, int *distintos){
    int i, tabla[256]; long suma=0;
    memset(tabla,0,sizeof tabla);
    *mn=255; *mx=0;
    for(i=0;i<n;i++){
        int l=(rgb[i*3]+rgb[i*3+1]+rgb[i*3+2])/3;
        if(l<*mn) *mn=l;
        if(l>*mx) *mx=l;
        suma+=l; tabla[l]++;
    }
    *mean=(double)suma/n;
    *distintos=0; for(i=0;i<256;i++) if(tabla[i]) (*distintos)++;
}

static void guarda_ppm(const char *ruta, const unsigned char *rgb, int w, int h){
    FILE *f=fopen(ruta,"wb");
    if(!f) return;
    fprintf(f,"P6\n%d %d\n255\n",w,h);
    fwrite(rgb,1,w*h*3,f);
    fclose(f);
}

int main(int argc, char **argv){
    const char *ppm="out/gpu.ppm";
    int cx=2,cy=2, i;
    const unsigned char *rgb;
    int mn,mx,distintos; double mean;
    if(argc>2 && strcmp(argv[1],"--ppm")==0) ppm=argv[2];

    dek_init();
    if(dek_gpu_init(GW,GH)!=0){
        printf("GPU no disponible (%s) — SKIP\n", dek_gpu_info());
        return 0;
    }
    printf("GPU: %s\n", dek_gpu_info());
    if(celda_libre(&cx,&cy))
        dek_set_player(cx+0.5, cy+0.5, 0.6);
    else
        dek_set_player(2.5, 2.5, 0.6);

    /* varias orientaciones para asegurar que la escena cambia con la camara */
    unsigned long firma[4];
    for(i=0;i<4;i++){
        char ruta[256]; unsigned long h=2166136261UL; int k;
        dek_set_player(cx+0.5, cy+0.5, 0.6 + i*1.4);
        if(dek_gpu_render()!=0){ printf("FALLO render\n"); return 1; }
        rgb=dek_gpu_rgb();
        if(!rgb){ printf("FALLO rgb null\n"); return 1; }
        stats(rgb,GW*GH,&mn,&mx,&mean,&distintos);
        for(k=0;k<GW*GH*3;k++){ h^=rgb[k]; h*=16777619UL; }
        firma[i]=h;
        printf("cam %d: min=%d max=%d media=%.1f tonos=%d firma=%lx\n",i,mn,mx,mean,distintos,h);
        if(mx-mn<15 || distintos<12){
            printf("FALLO: frame plano (rango %d, tonos %d)\n",mx-mn,distintos);
            return 1;
        }
        snprintf(ruta,sizeof ruta,"out/gpu_cam%d.ppm",i);
        guarda_ppm(ruta,rgb,GW,GH);
    }
    /* la escena debe cambiar al girar: no todas las firmas iguales */
    if(firma[0]==firma[1] && firma[1]==firma[2] && firma[2]==firma[3]){
        printf("FALLO: la camara no cambia la imagen\n"); return 1;
    }
    guarda_ppm(ppm,rgb,GW,GH);
    printf("PPM: %s\n",ppm);
    printf("GPU TODO OK\n");
    dek_gpu_apaga();
    return 0;
}
