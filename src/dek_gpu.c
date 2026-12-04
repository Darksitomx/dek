/* SPDX-License-Identifier: Apache-2.0 */
/* DEK 9.0 — backend GPU (OpenGL ES 2.0). Ver dek_gpu.h.
 *
 * Camino de render: geometria del nivel (muros/suelo/techo) -> GPU con
 * textura, luz direccional y niebla -> readback RGB. El nucleo no se toca.
 */
#include "dek_gpu.h"
#include "dek.h"

#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GLES2/gl2.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>

/* altura de un escalon y de los ojos: deben coincidir con el motor */
#define GPU_Z_ESCALON 0.30
#define GPU_Z_OJO     0.58
#define GPU_WALL_H    1.55

/* ------------------------------------------------------------------ */
/* estado GL                                                           */
/* ------------------------------------------------------------------ */
static EGLDisplay g_dpy = EGL_NO_DISPLAY;
static EGLContext g_ctx = EGL_NO_CONTEXT;
static EGLSurface g_surf = EGL_NO_SURFACE;
static int g_ancho = 0, g_alto = 0, g_listo = 0;
static char g_info[160] = "sin GPU";

static GLuint g_prog = 0;
static GLint  g_u_vp, g_u_tex, g_u_lightdir, g_u_fog, g_u_fogden, g_u_ambient;
static GLint  g_a_pos, g_a_uv, g_a_nrm, g_a_col;
static GLuint g_tex[DEK_NTEX];
static unsigned char *g_rgb = NULL;   /* readback w*h*3 */

/* lotes de geometria: muros, suelos, techos (cada uno con su textura) */
typedef struct { float *v; int n, cap; } lote_t;   /* 11 floats/vertice */
static lote_t g_muros, g_suelos, g_techos;

/* ------------------------------------------------------------------ */
/* matematicas minimas (mat4 columna-mayor, como OpenGL)               */
/* ------------------------------------------------------------------ */
static void mat_ident(float *m){ memset(m,0,16*sizeof(float)); m[0]=m[5]=m[10]=m[15]=1; }

static void mat_mul(float *r, const float *a, const float *b){
    float t[16]; int c, f, k;
    for(c=0;c<4;c++) for(f=0;f<4;f++){
        float s=0; for(k=0;k<4;k++) s += a[k*4+f]*b[c*4+k];
        t[c*4+f]=s;
    }
    memcpy(r,t,16*sizeof(float));
}

static void mat_look(float *m, const float *eye, const float *fwd, const float *up){
    float s[3], u[3], f[3]; int i;
    for(i=0;i<3;i++) f[i]=fwd[i];
    /* s = f x up */
    s[0]=f[1]*up[2]-f[2]*up[1]; s[1]=f[2]*up[0]-f[0]*up[2]; s[2]=f[0]*up[1]-f[1]*up[0];
    float sl=sqrtf(s[0]*s[0]+s[1]*s[1]+s[2]*s[2]); if(sl<1e-6f)sl=1;
    for(i=0;i<3;i++) s[i]/=sl;
    /* u = s x f */
    u[0]=s[1]*f[2]-s[2]*f[1]; u[1]=s[2]*f[0]-s[0]*f[2]; u[2]=s[0]*f[1]-s[1]*f[0];
    mat_ident(m);
    m[0]=s[0]; m[4]=s[1]; m[8]=s[2];
    m[1]=u[0]; m[5]=u[1]; m[9]=u[2];
    m[2]=-f[0]; m[6]=-f[1]; m[10]=-f[2];
    m[12]=-(s[0]*eye[0]+s[1]*eye[1]+s[2]*eye[2]);
    m[13]=-(u[0]*eye[0]+u[1]*eye[1]+u[2]*eye[2]);
    m[14]= (f[0]*eye[0]+f[1]*eye[1]+f[2]*eye[2]);
}

/* ------------------------------------------------------------------ */
/* EGL headless por plataforma de dispositivo                          */
/* ------------------------------------------------------------------ */
static EGLDisplay gpu_abre_display(void){
    PFNEGLQUERYDEVICESEXTPROC qd =
        (PFNEGLQUERYDEVICESEXTPROC)eglGetProcAddress("eglQueryDevicesEXT");
    PFNEGLGETPLATFORMDISPLAYEXTPROC gpd =
        (PFNEGLGETPLATFORMDISPLAYEXTPROC)eglGetProcAddress("eglGetPlatformDisplayEXT");
    /* 1) dispositivo (llvmpipe / GPU real): funciona sin ventana */
    if(qd && gpd){
        EGLDeviceEXT devs[16]; EGLint nd=0, i;
        if(qd(16,devs,&nd) && nd>0){
            for(i=0;i<nd;i++){
                EGLDisplay d = gpd(0x313F /*EGL_PLATFORM_DEVICE_EXT*/, devs[i], NULL);
                EGLint maj,min;
                if(d!=EGL_NO_DISPLAY && eglInitialize(d,&maj,&min)) return d;
            }
        }
        /* 2) surfaceless mesa */
        {
            EGLDisplay d = gpd(0x31D8 /*EGL_PLATFORM_SURFACELESS_MESA*/, EGL_DEFAULT_DISPLAY, NULL);
            EGLint maj,min;
            if(d!=EGL_NO_DISPLAY && eglInitialize(d,&maj,&min)) return d;
        }
    }
    /* 3) display por defecto (Android/escritorio con ventana) */
    {
        EGLDisplay d = eglGetDisplay(EGL_DEFAULT_DISPLAY);
        EGLint maj,min;
        if(d!=EGL_NO_DISPLAY && eglInitialize(d,&maj,&min)) return d;
    }
    return EGL_NO_DISPLAY;
}

/* ------------------------------------------------------------------ */
/* shaders                                                             */
/* ------------------------------------------------------------------ */
static const char *VS =
"attribute vec3 a_pos;\n"
"attribute vec2 a_uv;\n"
"attribute vec3 a_nrm;\n"
"attribute vec3 a_col;\n"
"uniform mat4 u_vp;\n"
"varying vec2 v_uv;\n"
"varying vec3 v_nrm;\n"
"varying vec3 v_col;\n"
"varying float v_depth;\n"
"void main(){\n"
"  gl_Position = u_vp * vec4(a_pos,1.0);\n"
"  v_uv=a_uv; v_nrm=a_nrm; v_col=a_col;\n"
"  v_depth = gl_Position.w;\n"
"}\n";

static const char *FS =
"precision mediump float;\n"
"varying vec2 v_uv;\n"
"varying vec3 v_nrm;\n"
"varying vec3 v_col;\n"
"varying float v_depth;\n"
"uniform sampler2D u_tex;\n"
"uniform vec3 u_lightdir;\n"
"uniform vec3 u_fog;\n"
"uniform float u_fogden;\n"
"uniform float u_ambient;\n"
"void main(){\n"
"  float t = texture2D(u_tex, v_uv).r;\n"
"  vec3 n = normalize(v_nrm);\n"
"  float d = max(dot(n, -u_lightdir), 0.0);\n"
"  float l = u_ambient + (1.0-u_ambient)*d;\n"
"  vec3 base = v_col * (0.35 + 0.65*t) * l;\n"
"  float f = clamp(1.0 - exp(-u_fogden*v_depth), 0.0, 1.0);\n"
"  gl_FragColor = vec4(mix(base, u_fog, f), 1.0);\n"
"}\n";

static GLuint compila(GLenum tipo, const char *src){
    GLuint s = glCreateShader(tipo);
    GLint ok=0;
    glShaderSource(s,1,&src,NULL);
    glCompileShader(s);
    glGetShaderiv(s,GL_COMPILE_STATUS,&ok);
    if(!ok){
        char log[512]; glGetShaderInfoLog(s,512,NULL,log);
        fprintf(stderr,"[gpu] shader: %s\n",log);
        glDeleteShader(s); return 0;
    }
    return s;
}

static int gpu_programa(void){
    GLuint vs=compila(GL_VERTEX_SHADER,VS), fs=compila(GL_FRAGMENT_SHADER,FS);
    GLint ok=0;
    if(!vs||!fs) return -1;
    g_prog=glCreateProgram();
    glAttachShader(g_prog,vs); glAttachShader(g_prog,fs);
    glLinkProgram(g_prog);
    glGetProgramiv(g_prog,GL_LINK_STATUS,&ok);
    glDeleteShader(vs); glDeleteShader(fs);
    if(!ok){ char log[512]; glGetProgramInfoLog(g_prog,512,NULL,log);
        fprintf(stderr,"[gpu] link: %s\n",log); return -1; }
    g_a_pos=glGetAttribLocation(g_prog,"a_pos");
    g_a_uv =glGetAttribLocation(g_prog,"a_uv");
    g_a_nrm=glGetAttribLocation(g_prog,"a_nrm");
    g_a_col=glGetAttribLocation(g_prog,"a_col");
    g_u_vp=glGetUniformLocation(g_prog,"u_vp");
    g_u_tex=glGetUniformLocation(g_prog,"u_tex");
    g_u_lightdir=glGetUniformLocation(g_prog,"u_lightdir");
    g_u_fog=glGetUniformLocation(g_prog,"u_fog");
    g_u_fogden=glGetUniformLocation(g_prog,"u_fogden");
    g_u_ambient=glGetUniformLocation(g_prog,"u_ambient");
    return 0;
}

/* ------------------------------------------------------------------ */
/* texturas: sube las del motor (luminancia) a la GPU                  */
/* ------------------------------------------------------------------ */
static void gpu_texturas(void){
    int i;
    glGenTextures(DEK_NTEX,g_tex);
    for(i=0;i<DEK_NTEX;i++){
        const unsigned char *src = dek_textura(i);
        glBindTexture(GL_TEXTURE_2D,g_tex[i]);
        glTexImage2D(GL_TEXTURE_2D,0,GL_LUMINANCE,DEK_TEX_W,DEK_TEX_H,0,
                     GL_LUMINANCE,GL_UNSIGNED_BYTE,src);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,GL_REPEAT);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,GL_REPEAT);
    }
}

/* ------------------------------------------------------------------ */
/* geometria del nivel                                                 */
/* ------------------------------------------------------------------ */
static void lote_push(lote_t *l, const float *verts, int nv){
    int need=(l->n+nv)*11;
    if(need>l->cap){
        int nc = l->cap? l->cap*2 : 4096;
        while(nc<need) nc*=2;
        l->v=(float*)realloc(l->v,nc*sizeof(float));
        l->cap=nc;
    }
    memcpy(l->v+l->n*11, verts, nv*11*sizeof(float));
    l->n+=nv;
}

/* anade un cuadrilatero (2 triangulos = 6 vertices). p0..p3 en orden,
 * normal n, color c, uv 0..1 por cara. */
static void quad(lote_t *l, const float *p0,const float *p1,const float *p2,const float *p3,
                 const float *n, const float *c){
    const float *pts[4]={p0,p1,p2,p3};
    const float uv[4][2]={{0,0},{1,0},{1,1},{0,1}};
    const int ord[6]={0,1,2, 0,2,3};
    float v[6*11]; int i;
    for(i=0;i<6;i++){
        const float *p=pts[ord[i]]; float *o=v+i*11;
        o[0]=p[0];o[1]=p[1];o[2]=p[2];
        o[3]=uv[ord[i]][0];o[4]=uv[ord[i]][1];
        o[5]=n[0];o[6]=n[1];o[7]=n[2];
        o[8]=c[0];o[9]=c[1];o[10]=c[2];
    }
    lote_push(l,v,6);
}

/* color de un material: tono medio-alto de su rampa, normalizado */
static void color_mat(int material, int def_ramp, float *c){
    const unsigned char *pal = dek_palette();
    int ramp = (material>=1 && material<=9)? dek_ramp_material(material) : def_ramp;
    int idx = ramp + 22; if(idx>255) idx=255;
    c[0]=pal[idx*3]/255.0f; c[1]=pal[idx*3+1]/255.0f; c[2]=pal[idx*3+2]/255.0f;
}

static void gpu_geometria(void){
    int x,y,d;
    int an = dek_mapa_ancho(), al = dek_mapa_alto();
    g_muros.n=g_suelos.n=g_techos.n=0;
    /* direcciones: +x,-x,+y,-y */
    const int dx[4]={1,-1,0,0}, dy[4]={0,0,1,-1};
    for(y=0;y<al;y++) for(x=0;x<an;x++){
        if(g_mapa[y][x]!=0){
            /* muro: caras expuestas hacia celdas libres */
            float c[3]; color_mat(g_mat_pared[y][x], RAMP_BRICK, c);
            float z0=0.0f, z1=GPU_WALL_H;
            for(d=0;d<4;d++){
                int nx=x+dx[d], ny=y+dy[d];
                int libre = (nx<0||ny<0||nx>=an||ny>=al)? 1 : (g_mapa[ny][nx]==0);
                if(!libre) continue;
                float n[3]={(float)dx[d],(float)dy[d],0};
                float p0[3],p1[3],p2[3],p3[3];
                if(d==0){ /* +x */
                    p0[0]=x+1;p0[1]=y;  p1[0]=x+1;p1[1]=y+1;
                }else if(d==1){ /* -x */
                    p0[0]=x;p0[1]=y+1;  p1[0]=x;p1[1]=y;
                }else if(d==2){ /* +y */
                    p0[0]=x+1;p0[1]=y+1;p1[0]=x;p1[1]=y+1;
                }else{ /* -y */
                    p0[0]=x;p0[1]=y;    p1[0]=x+1;p1[1]=y;
                }
                p0[2]=z0;p1[2]=z0;
                p2[0]=p1[0];p2[1]=p1[1];p2[2]=z1;
                p3[0]=p0[0];p3[1]=p0[1];p3[2]=z1;
                quad(&g_muros,p0,p1,p2,p3,n,c);
            }
        }else{
            /* suelo y techo de la celda libre */
            float fz=g_piso[y][x]*GPU_Z_ESCALON;
            float cz=g_techo[y][x]*GPU_Z_ESCALON;
            if(cz<=fz+0.4f) cz=fz+GPU_WALL_H;
            float cf[3],cc[3],nf[3]={0,0,1},nc[3]={0,0,-1};
            color_mat(g_mat_piso[y][x], RAMP_GREY, cf);
            color_mat(g_mat_techo[y][x], RAMP_BLUE, cc);
            float a[3]={x,y,fz}, b[3]={x+1,y,fz}, c2[3]={x+1,y+1,fz}, d2[3]={x,y+1,fz};
            quad(&g_suelos,a,b,c2,d2,nf,cf);
            float ta[3]={x,y,cz}, tb[3]={x,y+1,cz}, tc[3]={x+1,y+1,cz}, td[3]={x+1,y,cz};
            quad(&g_techos,ta,tb,tc,td,nc,cc);
        }
    }
}

/* ------------------------------------------------------------------ */
/* dibujo de un lote                                                   */
/* ------------------------------------------------------------------ */
static void gpu_lote(const lote_t *l, GLuint tex){
    GLsizei stride=11*sizeof(float);
    if(l->n==0) return;
    glBindTexture(GL_TEXTURE_2D,tex);
    glVertexAttribPointer(g_a_pos,3,GL_FLOAT,GL_FALSE,stride,l->v+0);
    glVertexAttribPointer(g_a_uv ,2,GL_FLOAT,GL_FALSE,stride,l->v+3);
    glVertexAttribPointer(g_a_nrm,3,GL_FLOAT,GL_FALSE,stride,l->v+5);
    glVertexAttribPointer(g_a_col,3,GL_FLOAT,GL_FALSE,stride,l->v+8);
    glDrawArrays(GL_TRIANGLES,0,l->n);
}

/* ------------------------------------------------------------------ */
/* API publica                                                         */
/* ------------------------------------------------------------------ */
int dek_gpu_init(int w, int h){
    EGLint n;
    EGLConfig cfg;
    EGLint ca[]={EGL_CONTEXT_CLIENT_VERSION,2,EGL_NONE};
    EGLint pa[]={EGL_WIDTH,w,EGL_HEIGHT,h,EGL_NONE};
    EGLint cfgattr[]={
        EGL_SURFACE_TYPE,EGL_PBUFFER_BIT,
        EGL_RENDERABLE_TYPE,EGL_OPENGL_ES2_BIT,
        EGL_RED_SIZE,8,EGL_GREEN_SIZE,8,EGL_BLUE_SIZE,8,EGL_ALPHA_SIZE,8,
        EGL_DEPTH_SIZE,16,EGL_NONE};
    if(g_listo) return 0;
    g_ancho=w; g_alto=h;
    g_dpy=gpu_abre_display();
    if(g_dpy==EGL_NO_DISPLAY){ snprintf(g_info,sizeof g_info,"EGL no disponible"); return -1; }
    eglBindAPI(EGL_OPENGL_ES_API);
    if(!eglChooseConfig(g_dpy,cfgattr,&cfg,1,&n)||n<1){ snprintf(g_info,sizeof g_info,"sin config EGL"); return -1; }
    g_ctx=eglCreateContext(g_dpy,cfg,EGL_NO_CONTEXT,ca);
    if(g_ctx==EGL_NO_CONTEXT){ snprintf(g_info,sizeof g_info,"sin contexto GLES2"); return -1; }
    g_surf=eglCreatePbufferSurface(g_dpy,cfg,pa);
    if(g_surf==EGL_NO_SURFACE){ snprintf(g_info,sizeof g_info,"sin superficie"); return -1; }
    if(!eglMakeCurrent(g_dpy,g_surf,g_surf,g_ctx)){ snprintf(g_info,sizeof g_info,"makeCurrent fallo"); return -1; }
    snprintf(g_info,sizeof g_info,"%s",(const char*)glGetString(GL_RENDERER));
    if(gpu_programa()!=0){ dek_gpu_apaga(); return -1; }
    gpu_texturas();
    g_rgb=(unsigned char*)malloc(w*h*3);
    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_LEQUAL);
    glEnable(GL_CULL_FACE);
    glCullFace(GL_BACK);
    glViewport(0,0,w,h);
    g_listo=1;
    return 0;
}

int dek_gpu_disponible(void){ return g_listo; }
const char *dek_gpu_info(void){ return g_info; }

int dek_gpu_render(void){
    float eye[3],fwd[3],up[3]={0,0,1},view[16],proj[16],vp[16];
    float yaw,pitch,plane,near=0.05f,far=80.0f;
    dek_player_t *p;
    if(!g_listo) return -1;
    gpu_geometria();
    p=dek_player();
    yaw=(float)dek_camara_yaw(); pitch=(float)dek_camara_pitch();
    eye[0]=(float)p->x; eye[1]=(float)p->y;
    eye[2]=(float)(dek_altura_suelo(p->x,p->y)+GPU_Z_OJO);
    fwd[0]=cosf(yaw)*cosf(pitch); fwd[1]=sinf(yaw)*cosf(pitch); fwd[2]=sinf(pitch);
    mat_look(view,eye,fwd,up);
    /* Proyeccion identica a la del raycaster: focal horizontal (W/2)/PLANE
       y vertical H/2 (anamorfica). Asi los sprites y el HUD software, que
       usan esa proyeccion, se alinean con la geometria GPU. */
    plane=0.5f/tanf((float)DEK_PI/6.0f);   /* FOV 60deg -> semiangulo 30deg */
    mat_ident(proj);
    proj[0]=1.0f/plane; proj[5]=1.0f;
    proj[10]=(far+near)/(near-far); proj[11]=-1.0f;
    proj[14]=(2.0f*far*near)/(near-far);
    mat_mul(vp,proj,view);

    glClearColor(0.02f,0.02f,0.03f,1);
    glClear(GL_COLOR_BUFFER_BIT|GL_DEPTH_BUFFER_BIT);
    glUseProgram(g_prog);
    glUniformMatrix4fv(g_u_vp,1,GL_FALSE,vp);
    glUniform1i(g_u_tex,0);
    glUniform3f(g_u_lightdir,-0.4f,-0.5f,-0.75f);
    glUniform3f(g_u_fog,0.02f,0.02f,0.03f);
    glUniform1f(g_u_fogden,0.045f);
    glUniform1f(g_u_ambient,0.35f);
    glEnableVertexAttribArray(g_a_pos);
    glEnableVertexAttribArray(g_a_uv);
    glEnableVertexAttribArray(g_a_nrm);
    glEnableVertexAttribArray(g_a_col);
    gpu_lote(&g_suelos,g_tex[0]);
    gpu_lote(&g_techos,g_tex[1]);
    gpu_lote(&g_muros,g_tex[2]);
    glFinish();
    /* readback RGBA -> RGB, invirtiendo filas (GL origen abajo-izquierda) */
    {
        unsigned char *rgba=(unsigned char*)malloc(g_ancho*g_alto*4);
        int y,x;
        glReadPixels(0,0,g_ancho,g_alto,GL_RGBA,GL_UNSIGNED_BYTE,rgba);
        for(y=0;y<g_alto;y++){
            const unsigned char *src=rgba+(g_alto-1-y)*g_ancho*4;
            unsigned char *dst=g_rgb+y*g_ancho*3;
            for(x=0;x<g_ancho;x++){ dst[x*3]=src[x*4]; dst[x*3+1]=src[x*4+1]; dst[x*3+2]=src[x*4+2]; }
        }
        free(rgba);
    }
    return 0;
}

const unsigned char *dek_gpu_rgb(void){ return g_rgb; }

void dek_gpu_apaga(void){
    if(g_dpy!=EGL_NO_DISPLAY){
        eglMakeCurrent(g_dpy,EGL_NO_SURFACE,EGL_NO_SURFACE,EGL_NO_CONTEXT);
        if(g_prog) glDeleteProgram(g_prog);
        glDeleteTextures(DEK_NTEX,g_tex);
        if(g_surf!=EGL_NO_SURFACE) eglDestroySurface(g_dpy,g_surf);
        if(g_ctx!=EGL_NO_CONTEXT) eglDestroyContext(g_dpy,g_ctx);
        eglTerminate(g_dpy);
    }
    free(g_rgb); g_rgb=NULL;
    free(g_muros.v); free(g_suelos.v); free(g_techos.v);
    g_muros.v=g_suelos.v=g_techos.v=NULL;
    g_muros.n=g_suelos.n=g_techos.n=0;
    g_muros.cap=g_suelos.cap=g_techos.cap=0;
    g_dpy=EGL_NO_DISPLAY; g_ctx=EGL_NO_CONTEXT; g_surf=EGL_NO_SURFACE;
    g_prog=0; g_listo=0;
}

void dek_gpu_conecta(void){
    static const dek_gpu_t hooks = {
        dek_gpu_init, dek_gpu_disponible, dek_gpu_render, dek_gpu_rgb, dek_gpu_info
    };
    dek_gpu_engancha(&hooks);
}
