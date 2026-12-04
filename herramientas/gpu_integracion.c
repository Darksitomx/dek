/* SPDX-License-Identifier: Apache-2.0 */
/* Prueba de integracion del backend GPU en el camino de frame en vivo.
 * Engancha el juego clasico (HUD + enemigos reales), renderiza con GPU y
 * sin GPU desde el MISMO estado, y comprueba:
 *   - la franja del HUD (abajo) es identica en ambos (software en los dos),
 *   - la banda del mundo (centro) difiere (GPU vs raycaster),
 *   - la composicion tiene mundo GPU visible (no todo software).
 * Guarda PPM de GPU, software y diferencia. Sin GPU -> SKIP (no falla).
 */
#include "dek.h"
#include "dek_gpu.h"
#include "dek_reglas.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

extern const dek_reglas_t *juego_clasico(void);

static void guarda(const char *ruta, const unsigned char *rgb){
    FILE *f=fopen(ruta,"wb");
    if(!f) return;
    fprintf(f,"P6\n%d %d\n255\n",DEK_W,DEK_H);
    fwrite(rgb,1,DEK_W*DEK_H*3,f);
    fclose(f);
}

int main(void){
    dek_input_t in;
    int k, x, y;
    unsigned char *gpu, *sw;
    int dif_hud=0, n_hud=0, dif_mundo=0, n_mundo=0;
    int y_hud0 = DEK_H-30;                 /* franja del HUD del juego */
    int y_m0 = 40, y_m1 = DEK_H-60;        /* banda del mundo (sin HUD ni mira) */

    dek_reglas_engancha(juego_clasico());
    dek_init();
    dek_gpu_conecta();
    if(!dek_gpu_activa()){
        printf("GPU no disponible — SKIP integracion\n");
        return 0;
    }
    printf("GPU: %s\n", dek_gpu_info());

    memset(&in,0,sizeof in);
    in.move=1.0;
    for(k=0;k<120;k++){
        in.turn = (k>80)?0.4:0.0;
        dek_advance_clock(1.0/60); dek_tick(1.0/60,&in);
    }

    gpu=(unsigned char*)malloc(DEK_W*DEK_H*3);
    sw =(unsigned char*)malloc(DEK_W*DEK_H*3);

    /* frame con GPU (mundo GPU + capa software encima) */
    dek_render();
    memcpy(gpu, dek_frame_rgb(), DEK_W*DEK_H*3);

    /* mismo estado, sin GPU: mundo raycaster + la misma capa software */
    dek_gpu_engancha(NULL);
    dek_render();
    memcpy(sw, dek_frame_rgb(), DEK_W*DEK_H*3);

    for(y=0;y<DEK_H;y++) for(x=0;x<DEK_W;x++){
        int i=(y*DEK_W+x)*3;
        int d = (gpu[i]!=sw[i]) || (gpu[i+1]!=sw[i+1]) || (gpu[i+2]!=sw[i+2]);
        if(y>=y_hud0){ n_hud++; dif_hud+=d; }
        else if(y>=y_m0 && y<y_m1 && x>=20 && x<DEK_W-20){ n_mundo++; dif_mundo+=d; }
    }
    printf("HUD  (abajo): %d/%d pixeles distintos (%.2f%%)\n",
           dif_hud,n_hud,100.0*dif_hud/n_hud);
    printf("Mundo(centro): %d/%d pixeles distintos (%.2f%%)\n",
           dif_mundo,n_mundo,100.0*dif_mundo/n_mundo);

    guarda("out/int_gpu.ppm",gpu);
    guarda("out/int_sw.ppm",sw);
    {
        unsigned char *dif=(unsigned char*)malloc(DEK_W*DEK_H*3);
        for(k=0;k<DEK_W*DEK_H;k++){
            int d=(gpu[k*3]!=sw[k*3])||(gpu[k*3+1]!=sw[k*3+1])||(gpu[k*3+2]!=sw[k*3+2]);
            dif[k*3]=d?255:0; dif[k*3+1]=d?255:0; dif[k*3+2]=d?255:0;
        }
        guarda("out/int_dif.ppm",dif);
        free(dif);
    }

    /* el HUD debe ser identico (software en ambos modos) */
    if(dif_hud > n_hud/100){
        printf("FALLO: el HUD cambia entre GPU y software (%d px)\n",dif_hud);
        return 1;
    }
    /* el mundo debe diferir (GPU no es el raycaster) */
    if(dif_mundo < n_mundo/5){
        printf("FALLO: el mundo GPU no difiere del software (%d px)\n",dif_mundo);
        return 1;
    }
    /* volver a activar GPU debe funcionar (toggle) */
    dek_gpu_conecta();
    if(!dek_gpu_activa()){ printf("FALLO: no reactiva GPU\n"); return 1; }
    dek_render();

    printf("INTEGRACION GPU TODO OK\n");
    free(gpu); free(sw);
    return 0;
}
