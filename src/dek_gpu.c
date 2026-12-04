/* SPDX-License-Identifier: Apache-2.0 */
/* DEK 9.0 — backend GPU (OpenGL ES 2.0), Fase B3. Ver dek_gpu.h.
 *
 * Camino de render (3 pasadas):
 *   1. shadow map: profundidad del mundo desde la luz direccional.
 *   2. escena: geometria con textura + mapa de normales (TBN), luz
 *      direccional con sombra, linterna dinamica del jugador y niebla.
 *   3. post-proceso: tonemap + gamma + vineta sobre la escena.
 * El nucleo no se toca: el nivel y la camara se leen por la API publica.
 * La geometria se cachea y solo se reconstruye si el nivel cambia.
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
#define GPU_SHADOW    1024
#define GPU_VFLOATS   14   /* pos3 uv2 nrm3 tan3 col3 */

/* ------------------------------------------------------------------ */
/* estado GL                                                           */
/* ------------------------------------------------------------------ */
static EGLDisplay g_dpy = EGL_NO_DISPLAY;
static EGLContext g_ctx = EGL_NO_CONTEXT;
static EGLSurface g_surf = EGL_NO_SURFACE;
static int g_ancho = 0, g_alto = 0, g_listo = 0;
static char g_info[160] = "sin GPU";

/* programa principal */
static GLuint g_prog = 0;
static GLint g_u_vp, g_u_lightvp, g_u_tex, g_u_nmap, g_u_shadow;
static GLint g_u_lightdir, g_u_fog, g_u_fogden, g_u_ambient, g_u_normalstr;
static GLint g_u_flashpos, g_u_flashdir, g_u_flashon, g_u_flashrange;
static GLint g_a_pos, g_a_uv, g_a_nrm, g_a_tan, g_a_col;
/* programa de sombra */
static GLuint g_prog_s = 0; static GLint g_us_vp, g_as_pos;
/* programa de post-proceso */
static GLuint g_prog_p = 0; static GLint g_up_scene; static GLint g_ap_pos;
static GLuint g_quad_vbo = 0;

static GLuint g_tex[DEK_NTEX];      /* heightmaps (luminancia) */
static GLuint g_nmtex[DEK_NTEX];    /* mapas de normales derivados */
static GLuint g_shadow_tex = 0, g_shadow_fbo = 0, g_shadow_depth = 0;
static GLuint g_scene_tex = 0, g_scene_fbo = 0, g_scene_depth = 0;
static unsigned char *g_rgb = NULL;

/* lotes de geometria: muros, suelos, techos (cada uno con su textura) */
typedef struct { float *v; int n, cap; } lote_t;
static lote_t g_muros, g_suelos, g_techos;
static unsigned long g_geom_hash = 0; static int g_geom_valida = 0;
static int g_rebuilds = 0;   /* veces que se reconstruyo la geometria (test) */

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
    s[0]=f[1]*up[2]-f[2]*up[1]; s[1]=f[2]*up[0]-f[0]*up[2]; s[2]=f[0]*up[1]-f[1]*up[0];
    float sl=sqrtf(s[0]*s[0]+s[1]*s[1]+s[2]*s[2]); if(sl<1e-6f)sl=1;
    for(i=0;i<3;i++) s[i]/=sl;
    u[0]=s[1]*f[2]-s[2]*f[1]; u[1]=s[2]*f[0]-s[0]*f[2]; u[2]=s[0]*f[1]-s[1]*f[0];
    mat_ident(m);
    m[0]=s[0]; m[4]=s[1]; m[8]=s[2];
    m[1]=u[0]; m[5]=u[1]; m[9]=u[2];
    m[2]=-f[0]; m[6]=-f[1]; m[10]=-f[2];
    m[12]=-(s[0]*eye[0]+s[1]*eye[1]+s[2]*eye[2]);
    m[13]=-(u[0]*eye[0]+u[1]*eye[1]+u[2]*eye[2]);
    m[14]= (f[0]*eye[0]+f[1]*eye[1]+f[2]*eye[2]);
}

static void mat_ortho(float *m, float l, float r, float b, float t, float n, float f){
    mat_ident(m);
    m[0]=2.0f/(r-l); m[5]=2.0f/(t-b); m[10]=-2.0f/(f-n);
    m[12]=-(r+l)/(r-l); m[13]=-(t+b)/(t-b); m[14]=-(f+n)/(f-n);
}

/* ------------------------------------------------------------------ */
/* EGL headless por plataforma de dispositivo                          */
/* ------------------------------------------------------------------ */
static EGLDisplay gpu_abre_display(void){
    PFNEGLQUERYDEVICESEXTPROC qd =
        (PFNEGLQUERYDEVICESEXTPROC)eglGetProcAddress("eglQueryDevicesEXT");
    PFNEGLGETPLATFORMDISPLAYEXTPROC gpd =
        (PFNEGLGETPLATFORMDISPLAYEXTPROC)eglGetProcAddress("eglGetPlatformDisplayEXT");
    if(qd && gpd){
        EGLDeviceEXT devs[16]; EGLint nd=0, i;
        if(qd(16,devs,&nd) && nd>0){
            for(i=0;i<nd;i++){
                EGLDisplay d = gpd(0x313F /*EGL_PLATFORM_DEVICE_EXT*/, devs[i], NULL);
                EGLint maj,min;
                if(d!=EGL_NO_DISPLAY && eglInitialize(d,&maj,&min)) return d;
            }
        }
        {
            EGLDisplay d = gpd(0x31D8 /*EGL_PLATFORM_SURFACELESS_MESA*/, EGL_DEFAULT_DISPLAY, NULL);
            EGLint maj,min;
            if(d!=EGL_NO_DISPLAY && eglInitialize(d,&maj,&min)) return d;
        }
    }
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
"attribute vec3 a_tan;\n"
"attribute vec3 a_col;\n"
"uniform mat4 u_vp;\n"
"uniform mat4 u_lightvp;\n"
"varying vec2 v_uv;\n"
"varying vec3 v_nrm;\n"
"varying vec3 v_tan;\n"
"varying vec3 v_col;\n"
"varying vec3 v_world;\n"
"varying vec4 v_lightpos;\n"
"varying float v_depth;\n"
"void main(){\n"
"  gl_Position = u_vp * vec4(a_pos,1.0);\n"
"  v_uv=a_uv; v_nrm=a_nrm; v_tan=a_tan; v_col=a_col; v_world=a_pos;\n"
"  v_lightpos = u_lightvp * vec4(a_pos,1.0);\n"
"  v_depth = gl_Position.w;\n"
"}\n";

static const char *FS =
"precision mediump float;\n"
"varying vec2 v_uv;\n"
"varying vec3 v_nrm;\n"
"varying vec3 v_tan;\n"
"varying vec3 v_col;\n"
"varying vec3 v_world;\n"
"varying vec4 v_lightpos;\n"
"varying float v_depth;\n"
"uniform sampler2D u_tex;\n"
"uniform sampler2D u_nmap;\n"
"uniform sampler2D u_shadow;\n"
"uniform vec3 u_lightdir;\n"
"uniform vec3 u_fog;\n"
"uniform float u_fogden;\n"
"uniform float u_ambient;\n"
"uniform float u_normalstr;\n"
"uniform vec3 u_flashpos;\n"
"uniform vec3 u_flashdir;\n"
"uniform float u_flashon;\n"
"uniform float u_flashrange;\n"
"float unpackdepth(vec4 c){ return dot(c, vec4(1.0,1.0/255.0,1.0/65025.0,1.0/16581375.0)); }\n"
"void main(){\n"
"  float t = texture2D(u_tex, v_uv).r;\n"
"  vec3 n = normalize(v_nrm);\n"
"  vec3 tn = normalize(v_tan);\n"
"  vec3 bn = normalize(cross(n, tn));\n"
"  vec3 nm = texture2D(u_nmap, v_uv).xyz * 2.0 - 1.0;\n"
"  nm.xy *= u_normalstr;\n"
"  vec3 N = normalize(tn*nm.x + bn*nm.y + n*nm.z);\n"
"  float diff = max(dot(N, -u_lightdir), 0.0);\n"
"  float shadow = 1.0;\n"
"  vec3 lp = v_lightpos.xyz / v_lightpos.w;\n"
"  if(lp.x>=0.0 && lp.x<=1.0 && lp.y>=0.0 && lp.y<=1.0 && lp.z<=1.0){\n"
"    float sd = unpackdepth(texture2D(u_shadow, lp.xy));\n"
"    if(lp.z - 0.006 > sd) shadow = 0.5;\n"
"  }\n"
"  float l = u_ambient + (1.0-u_ambient)*diff*shadow;\n"
"  if(u_flashon > 0.5){\n"
"    vec3 L = u_flashpos - v_world;\n"
"    float dist = length(L);\n"
"    L /= max(dist, 0.001);\n"
"    float spot = dot(-L, u_flashdir);\n"
"    float cone = smoothstep(0.50, 0.84, spot);\n"
"    float att = clamp(1.0 - dist/u_flashrange, 0.0, 1.0);\n"
"    float fd = max(dot(N, L), 0.0);\n"
"    l += cone * att * att * fd * 2.4;\n"
"  }\n"
"  vec3 base = v_col * (0.35 + 0.65*t) * l;\n"
"  float f = clamp(1.0 - exp(-u_fogden*v_depth), 0.0, 1.0);\n"
"  gl_FragColor = vec4(mix(base, u_fog, f), 1.0);\n"
"}\n";

static const char *VS_S =
"attribute vec3 a_pos;\n"
"uniform mat4 u_lightvp;\n"
"void main(){ gl_Position = u_lightvp * vec4(a_pos,1.0); }\n";

static const char *FS_S =
"precision mediump float;\n"
"vec4 packdepth(float d){\n"
"  vec4 e = vec4(1.0,255.0,65025.0,16581375.0)*d;\n"
"  e = fract(e);\n"
"  e -= e.yzww * vec4(1.0/255.0,1.0/255.0,1.0/255.0,0.0);\n"
"  return e;\n"
"}\n"
"void main(){ gl_FragColor = packdepth(gl_FragCoord.z); }\n";

static const char *VS_P =
"attribute vec2 a_pos;\n"
"varying vec2 v_uv;\n"
"void main(){ v_uv = a_pos*0.5+0.5; gl_Position = vec4(a_pos,0.0,1.0); }\n";

static const char *FS_P =
"precision mediump float;\n"
"varying vec2 v_uv;\n"
"uniform sampler2D u_scene;\n"
"void main(){\n"
"  vec3 c = texture2D(u_scene, v_uv).rgb;\n"
"  c = c / (c + vec3(0.45)) * 1.30;\n"
"  c = pow(c, vec3(1.0/1.12));\n"
"  vec2 q = v_uv - 0.5;\n"
"  float vig = 1.0 - dot(q,q)*0.85;\n"
"  c *= clamp(vig, 0.0, 1.0);\n"
"  gl_FragColor = vec4(c, 1.0);\n"
"}\n";

static GLuint compila(GLenum tipo, const char *src){
    GLuint s = glCreateShader(tipo);
    GLint ok=0;
    glShaderSource(s,1,&src,NULL);
    glCompileShader(s);
    glGetShaderiv(s,GL_COMPILE_STATUS,&ok);
    if(!ok){
        char log[1024]; glGetShaderInfoLog(s,1024,NULL,log);
        fprintf(stderr,"[gpu] shader: %s\n",log);
        glDeleteShader(s); return 0;
    }
    return s;
}

static GLuint enlaza(const char *vs_src, const char *fs_src){
    GLuint vs=compila(GL_VERTEX_SHADER,vs_src), fs=compila(GL_FRAGMENT_SHADER,fs_src);
    GLuint p; GLint ok=0;
    if(!vs||!fs) return 0;
    p=glCreateProgram();
    glAttachShader(p,vs); glAttachShader(p,fs);
    glLinkProgram(p);
    glGetProgramiv(p,GL_LINK_STATUS,&ok);
    glDeleteShader(vs); glDeleteShader(fs);
    if(!ok){ char log[1024]; glGetProgramInfoLog(p,1024,NULL,log);
        fprintf(stderr,"[gpu] link: %s\n",log); glDeleteProgram(p); return 0; }
    return p;
}

static int gpu_programas(void){
    g_prog=enlaza(VS,FS);
    if(!g_prog) return -1;
    g_a_pos=glGetAttribLocation(g_prog,"a_pos");
    g_a_uv =glGetAttribLocation(g_prog,"a_uv");
    g_a_nrm=glGetAttribLocation(g_prog,"a_nrm");
    g_a_tan=glGetAttribLocation(g_prog,"a_tan");
    g_a_col=glGetAttribLocation(g_prog,"a_col");
    g_u_vp=glGetUniformLocation(g_prog,"u_vp");
    g_u_lightvp=glGetUniformLocation(g_prog,"u_lightvp");
    g_u_tex=glGetUniformLocation(g_prog,"u_tex");
    g_u_nmap=glGetUniformLocation(g_prog,"u_nmap");
    g_u_shadow=glGetUniformLocation(g_prog,"u_shadow");
    g_u_lightdir=glGetUniformLocation(g_prog,"u_lightdir");
    g_u_fog=glGetUniformLocation(g_prog,"u_fog");
    g_u_fogden=glGetUniformLocation(g_prog,"u_fogden");
    g_u_ambient=glGetUniformLocation(g_prog,"u_ambient");
    g_u_normalstr=glGetUniformLocation(g_prog,"u_normalstr");
    g_u_flashpos=glGetUniformLocation(g_prog,"u_flashpos");
    g_u_flashdir=glGetUniformLocation(g_prog,"u_flashdir");
    g_u_flashon=glGetUniformLocation(g_prog,"u_flashon");
    g_u_flashrange=glGetUniformLocation(g_prog,"u_flashrange");
    g_prog_s=enlaza(VS_S,FS_S);
    if(!g_prog_s) return -1;
    g_us_vp=glGetUniformLocation(g_prog_s,"u_lightvp");
    g_as_pos=glGetAttribLocation(g_prog_s,"a_pos");
    g_prog_p=enlaza(VS_P,FS_P);
    if(!g_prog_p) return -1;
    g_up_scene=glGetUniformLocation(g_prog_p,"u_scene");
    g_ap_pos=glGetAttribLocation(g_prog_p,"a_pos");
    return 0;
}

/* ------------------------------------------------------------------ */
/* texturas: heightmaps del motor + mapas de normales derivados        */
/* ------------------------------------------------------------------ */
static void gpu_texturas(void){
    int i,x,y;
    unsigned char *nm=(unsigned char*)malloc(DEK_TEX_W*DEK_TEX_H*3);
    glGenTextures(DEK_NTEX,g_tex);
    glGenTextures(DEK_NTEX,g_nmtex);
    for(i=0;i<DEK_NTEX;i++){
        const unsigned char *src = dek_textura(i);
        glBindTexture(GL_TEXTURE_2D,g_tex[i]);
        glTexImage2D(GL_TEXTURE_2D,0,GL_LUMINANCE,DEK_TEX_W,DEK_TEX_H,0,
                     GL_LUMINANCE,GL_UNSIGNED_BYTE,src);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,GL_REPEAT);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,GL_REPEAT);
        /* normal map: gradiente del heightmap (Sobel central, con wrap) */
        for(y=0;y<DEK_TEX_H;y++) for(x=0;x<DEK_TEX_W;x++){
            float hl=src[y*DEK_TEX_W+((x-1+DEK_TEX_W)%DEK_TEX_W)]/255.0f;
            float hr=src[y*DEK_TEX_W+((x+1)%DEK_TEX_W)]/255.0f;
            float hd=src[((y-1+DEK_TEX_H)%DEK_TEX_H)*DEK_TEX_W+x]/255.0f;
            float hu=src[((y+1)%DEK_TEX_H)*DEK_TEX_W+x]/255.0f;
            float dx=(hr-hl)*3.0f, dy=(hu-hd)*3.0f;
            float inv=1.0f/sqrtf(dx*dx+dy*dy+1.0f);
            float nx=-dx*inv, ny=-dy*inv, nz=inv;
            unsigned char *o=nm+(y*DEK_TEX_W+x)*3;
            o[0]=(unsigned char)((nx*0.5f+0.5f)*255);
            o[1]=(unsigned char)((ny*0.5f+0.5f)*255);
            o[2]=(unsigned char)((nz*0.5f+0.5f)*255);
        }
        glBindTexture(GL_TEXTURE_2D,g_nmtex[i]);
        glTexImage2D(GL_TEXTURE_2D,0,GL_RGB,DEK_TEX_W,DEK_TEX_H,0,
                     GL_RGB,GL_UNSIGNED_BYTE,nm);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,GL_REPEAT);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,GL_REPEAT);
    }
    free(nm);
}

/* ------------------------------------------------------------------ */
/* FBOs: shadow map y escena (para post-proceso)                       */
/* ------------------------------------------------------------------ */
static int gpu_fbo(GLuint *fbo, GLuint *tex, GLuint *depth, int w, int h){
    glGenTextures(1,tex);
    glBindTexture(GL_TEXTURE_2D,*tex);
    glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA,w,h,0,GL_RGBA,GL_UNSIGNED_BYTE,NULL);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,GL_CLAMP_TO_EDGE);
    glGenRenderbuffers(1,depth);
    glBindRenderbuffer(GL_RENDERBUFFER,*depth);
    glRenderbufferStorage(GL_RENDERBUFFER,GL_DEPTH_COMPONENT16,w,h);
    glGenFramebuffers(1,fbo);
    glBindFramebuffer(GL_FRAMEBUFFER,*fbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER,GL_COLOR_ATTACHMENT0,GL_TEXTURE_2D,*tex,0);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER,GL_DEPTH_ATTACHMENT,GL_RENDERBUFFER,*depth);
    if(glCheckFramebufferStatus(GL_FRAMEBUFFER)!=GL_FRAMEBUFFER_COMPLETE){
        glBindFramebuffer(GL_FRAMEBUFFER,0);
        return -1;
    }
    glBindFramebuffer(GL_FRAMEBUFFER,0);
    return 0;
}

/* ------------------------------------------------------------------ */
/* geometria del nivel (cacheada por checksum del nivel)               */
/* ------------------------------------------------------------------ */
static void lote_push(lote_t *l, const float *verts, int nv){
    int need=(l->n+nv)*GPU_VFLOATS;
    if(need>l->cap){
        int nc = l->cap? l->cap*2 : 4096;
        while(nc<need) nc*=2;
        l->v=(float*)realloc(l->v,nc*sizeof(float));
        l->cap=nc;
    }
    memcpy(l->v+l->n*GPU_VFLOATS, verts, nv*GPU_VFLOATS*sizeof(float));
    l->n+=nv;
}

/* cuadrilatero (2 triangulos = 6 vertices) con normal y tangente */
static void quad(lote_t *l, const float *p0,const float *p1,const float *p2,const float *p3,
                 const float *n, const float *tan, const float *c){
    const float *pts[4]={p0,p1,p2,p3};
    const float uv[4][2]={{0,0},{1,0},{1,1},{0,1}};
    const int ord[6]={0,1,2, 0,2,3};
    float v[6*GPU_VFLOATS]; int i;
    for(i=0;i<6;i++){
        const float *p=pts[ord[i]]; float *o=v+i*GPU_VFLOATS;
        o[0]=p[0];o[1]=p[1];o[2]=p[2];
        o[3]=uv[ord[i]][0];o[4]=uv[ord[i]][1];
        o[5]=n[0];o[6]=n[1];o[7]=n[2];
        o[8]=tan[0];o[9]=tan[1];o[10]=tan[2];
        o[11]=c[0];o[12]=c[1];o[13]=c[2];
    }
    lote_push(l,v,6);
}

static void color_mat(int material, int def_ramp, float *c){
    const unsigned char *pal = dek_palette();
    int ramp = (material>=1 && material<=9)? dek_ramp_material(material) : def_ramp;
    int idx = ramp + 22; if(idx>255) idx=255;
    c[0]=pal[idx*3]/255.0f; c[1]=pal[idx*3+1]/255.0f; c[2]=pal[idx*3+2]/255.0f;
}

/* checksum FNV-1a del nivel: si no cambia, la geometria se reutiliza */
static unsigned long gpu_nivel_hash(void){
    int an=dek_mapa_ancho(), al=dek_mapa_alto(), x, y;
    unsigned long h=2166136261UL;
    for(y=0;y<al;y++) for(x=0;x<an;x++){
        h=(h^(unsigned char)g_mapa[y][x])*16777619UL;
        h=(h^(unsigned char)g_piso[y][x])*16777619UL;
        h=(h^(unsigned char)g_techo[y][x])*16777619UL;
        h=(h^(unsigned char)g_mat_pared[y][x])*16777619UL;
        h=(h^(unsigned char)g_mat_piso[y][x])*16777619UL;
        h=(h^(unsigned char)g_mat_techo[y][x])*16777619UL;
    }
    return h;
}

static void gpu_geometria(void){
    int x,y,d;
    int an = dek_mapa_ancho(), al = dek_mapa_alto();
    unsigned long h = gpu_nivel_hash();
    if(g_geom_valida && h==g_geom_hash) return;   /* cache: nivel sin cambios */
    g_geom_hash=h; g_geom_valida=1; g_rebuilds++;
    g_muros.n=g_suelos.n=g_techos.n=0;
    const int dx[4]={1,-1,0,0}, dy[4]={0,0,1,-1};
    /* tangente por direccion de cara (u a lo largo de la cara) */
    const float tans[4][3]={{0,1,0},{0,-1,0},{-1,0,0},{1,0,0}};
    for(y=0;y<al;y++) for(x=0;x<an;x++){
        if(g_mapa[y][x]!=0){
            float c[3]; color_mat(g_mat_pared[y][x], RAMP_BRICK, c);
            /* el muro llega hasta su techo (y algo mas, oculto tras el):
               si no, en salas altas queda un hueco entre muro y techo */
            float z0=0.0f, z1=fmaxf(GPU_WALL_H, g_techo[y][x]*GPU_Z_ESCALON)+0.5f;
            for(d=0;d<4;d++){
                int nx=x+dx[d], ny=y+dy[d];
                int libre = (nx<0||ny<0||nx>=an||ny>=al)? 1 : (g_mapa[ny][nx]==0);
                if(!libre) continue;
                float n[3]={(float)dx[d],(float)dy[d],0};
                float p0[3],p1[3],p2[3],p3[3];
                if(d==0){ p0[0]=x+1;p0[1]=y;  p1[0]=x+1;p1[1]=y+1; }
                else if(d==1){ p0[0]=x;p0[1]=y+1;  p1[0]=x;p1[1]=y; }
                else if(d==2){ p0[0]=x+1;p0[1]=y+1;p1[0]=x;p1[1]=y+1; }
                else{ p0[0]=x;p0[1]=y;    p1[0]=x+1;p1[1]=y; }
                p0[2]=z0;p1[2]=z0;
                p2[0]=p1[0];p2[1]=p1[1];p2[2]=z1;
                p3[0]=p0[0];p3[1]=p0[1];p3[2]=z1;
                quad(&g_muros,p0,p1,p2,p3,n,tans[d],c);
            }
            /* cara superior del muro: si se mira desde arriba no queda un
               hueco negro (el raycaster nunca la necesitaba) */
            {
                float nt[3]={0,0,1}, tt[3]={1,0,0};
                float a[3]={x,y,z1}, b[3]={x+1,y,z1}, c2[3]={x+1,y+1,z1}, d2[3]={x,y+1,z1};
                quad(&g_muros,a,b,c2,d2,nt,tt,c);
            }
        }else{
            float fz=g_piso[y][x]*GPU_Z_ESCALON;
            /* techo: al menos la altura del muro y con holgura sobre el suelo
               para que la camara (suelo+0.58) quepa DENTRO de la sala. Sin
               esto, un nivel con g_techo bajo dejaba la camara sobre el techo
               y el suelo aparecia como un hueco negro. */
            float cz=fmaxf(fz+0.75f, fmaxf(g_techo[y][x]*GPU_Z_ESCALON, GPU_WALL_H));
            float cf[3],cc[3],nf[3]={0,0,1},nc[3]={0,0,-1};
            float tf[3]={1,0,0}, tc[3]={0,1,0};
            color_mat(g_mat_piso[y][x], RAMP_GREY, cf);
            color_mat(g_mat_techo[y][x], RAMP_BLUE, cc);
            float a[3]={x,y,fz}, b[3]={x+1,y,fz}, c2[3]={x+1,y+1,fz}, d2[3]={x,y+1,fz};
            quad(&g_suelos,a,b,c2,d2,nf,tf,cf);
            float ta[3]={x,y,cz}, tb[3]={x,y+1,cz}, tc2[3]={x+1,y+1,cz}, td[3]={x+1,y,cz};
            quad(&g_techos,ta,tb,tc2,td,nc,tc,cc);
        }
    }
}

/* ------------------------------------------------------------------ */
/* dibujo de un lote (programa principal o de sombra)                  */
/* ------------------------------------------------------------------ */
static void gpu_lote(const lote_t *l, GLuint tex, GLuint nmtex){
    GLsizei stride=GPU_VFLOATS*sizeof(float);
    if(l->n==0) return;
    glActiveTexture(GL_TEXTURE0); glBindTexture(GL_TEXTURE_2D,tex);
    glActiveTexture(GL_TEXTURE1); glBindTexture(GL_TEXTURE_2D,nmtex);
    glVertexAttribPointer(g_a_pos,3,GL_FLOAT,GL_FALSE,stride,l->v+0);
    glVertexAttribPointer(g_a_uv ,2,GL_FLOAT,GL_FALSE,stride,l->v+3);
    glVertexAttribPointer(g_a_nrm,3,GL_FLOAT,GL_FALSE,stride,l->v+5);
    glVertexAttribPointer(g_a_tan,3,GL_FLOAT,GL_FALSE,stride,l->v+8);
    glVertexAttribPointer(g_a_col,3,GL_FLOAT,GL_FALSE,stride,l->v+11);
    glDrawArrays(GL_TRIANGLES,0,l->n);
}

static void gpu_lote_s(const lote_t *l){
    GLsizei stride=GPU_VFLOATS*sizeof(float);
    if(l->n==0) return;
    glVertexAttribPointer(g_as_pos,3,GL_FLOAT,GL_FALSE,stride,l->v+0);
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
    static const float quadv[]={-1,-1, 1,-1, 1,1, -1,-1, 1,1, -1,1};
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
    if(gpu_programas()!=0){ dek_gpu_apaga(); return -1; }
    gpu_texturas();
    if(gpu_fbo(&g_shadow_fbo,&g_shadow_tex,&g_shadow_depth,GPU_SHADOW,GPU_SHADOW)!=0){ dek_gpu_apaga(); return -1; }
    if(gpu_fbo(&g_scene_fbo,&g_scene_tex,&g_scene_depth,w,h)!=0){ dek_gpu_apaga(); return -1; }
    glGenBuffers(1,&g_quad_vbo);
    glBindBuffer(GL_ARRAY_BUFFER,g_quad_vbo);
    glBufferData(GL_ARRAY_BUFFER,sizeof quadv,quadv,GL_STATIC_DRAW);
    glBindBuffer(GL_ARRAY_BUFFER,0);
    g_rgb=(unsigned char*)malloc(w*h*3);
    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_LEQUAL);
    /* sin culling: el mundo se ve por ambas caras (suelos/techos vistos
       desde abajo, ledges), como el raycaster. Evita huecos negros. */
    glDisable(GL_CULL_FACE);
    g_listo=1;
    return 0;
}

int dek_gpu_disponible(void){ return g_listo; }
const char *dek_gpu_info(void){ return g_info; }
int dek_gpu_reconstrucciones(void){ return g_rebuilds; }

int dek_gpu_render(void){
    float eye[3],fwd[3],up[3]={0,0,1},view[16],proj[16],vp[16];
    float yaw,pitch,plane,near=0.05f,far=80.0f;
    float ldir[3],leye[3],lview[16],lproj[16],lvp[16];
    float flashon, flashrange;
    dek_player_t *p;
    if(!g_listo) return -1;
    gpu_geometria();
    p=dek_player();
    yaw=(float)dek_camara_yaw(); pitch=(float)dek_camara_pitch();
    eye[0]=(float)p->x; eye[1]=(float)p->y;
    eye[2]=(float)(dek_altura_suelo(p->x,p->y)+GPU_Z_OJO);
    fwd[0]=cosf(yaw)*cosf(pitch); fwd[1]=sinf(yaw)*cosf(pitch); fwd[2]=sinf(pitch);
    mat_look(view,eye,fwd,up);
    plane=0.5f/tanf((float)DEK_PI/6.0f);
    mat_ident(proj);
    proj[0]=1.0f/plane; proj[5]=1.0f;
    proj[10]=(far+near)/(near-far); proj[11]=-1.0f;
    proj[14]=(2.0f*far*near)/(near-far);
    mat_mul(vp,proj,view);

    /* luz direccional + su shadow map (ortografica centrada en el jugador) */
    {
        float inv=1.0f/sqrtf(0.4f*0.4f+0.5f*0.5f+0.75f*0.75f);
        ldir[0]=-0.4f*inv; ldir[1]=-0.5f*inv; ldir[2]=-0.75f*inv;
    }
    leye[0]=eye[0]-ldir[0]*25.0f; leye[1]=eye[1]-ldir[1]*25.0f; leye[2]=eye[2]-ldir[2]*25.0f;
    mat_look(lview,leye,ldir,up);
    mat_ortho(lproj,-16,16,-16,16,1,60);
    mat_mul(lvp,lproj,lview);

    flashon = dek_linterna_estado(NULL) ? 1.0f : 0.0f;
    { double alc=14.0; dek_linterna_estado(&alc); flashrange=(float)alc; }

    /* ---- pasada 1: shadow map ---- */
    glBindFramebuffer(GL_FRAMEBUFFER,g_shadow_fbo);
    glViewport(0,0,GPU_SHADOW,GPU_SHADOW);
    glClearColor(1,1,1,1);
    glClear(GL_COLOR_BUFFER_BIT|GL_DEPTH_BUFFER_BIT);
    glUseProgram(g_prog_s);
    glUniformMatrix4fv(g_us_vp,1,GL_FALSE,lvp);
    glEnableVertexAttribArray(g_as_pos);
    gpu_lote_s(&g_suelos); gpu_lote_s(&g_techos); gpu_lote_s(&g_muros);
    glDisableVertexAttribArray(g_as_pos);

    /* ---- pasada 2: escena ---- */
    glBindFramebuffer(GL_FRAMEBUFFER,g_scene_fbo);
    glViewport(0,0,g_ancho,g_alto);
    glClearColor(0.02f,0.02f,0.03f,1);
    glClear(GL_COLOR_BUFFER_BIT|GL_DEPTH_BUFFER_BIT);
    glUseProgram(g_prog);
    glUniformMatrix4fv(g_u_vp,1,GL_FALSE,vp);
    glUniformMatrix4fv(g_u_lightvp,1,GL_FALSE,lvp);
    glUniform1i(g_u_tex,0);
    glUniform1i(g_u_nmap,1);
    glUniform1i(g_u_shadow,2);
    glUniform3f(g_u_lightdir,ldir[0],ldir[1],ldir[2]);
    glUniform3f(g_u_fog,0.02f,0.02f,0.03f);
    glUniform1f(g_u_fogden,0.045f);
    glUniform1f(g_u_ambient,0.35f);
    glUniform1f(g_u_normalstr,1.0f);
    glUniform3f(g_u_flashpos,eye[0],eye[1],eye[2]);
    glUniform3f(g_u_flashdir,fwd[0],fwd[1],fwd[2]);
    glUniform1f(g_u_flashon,flashon);
    glUniform1f(g_u_flashrange,flashrange);
    glActiveTexture(GL_TEXTURE2); glBindTexture(GL_TEXTURE_2D,g_shadow_tex);
    glEnableVertexAttribArray(g_a_pos);
    glEnableVertexAttribArray(g_a_uv);
    glEnableVertexAttribArray(g_a_nrm);
    glEnableVertexAttribArray(g_a_tan);
    glEnableVertexAttribArray(g_a_col);
    gpu_lote(&g_suelos,g_tex[0],g_nmtex[0]);
    gpu_lote(&g_techos,g_tex[1],g_nmtex[1]);
    gpu_lote(&g_muros,g_tex[2],g_nmtex[2]);
    glDisableVertexAttribArray(g_a_pos);
    glDisableVertexAttribArray(g_a_uv);
    glDisableVertexAttribArray(g_a_nrm);
    glDisableVertexAttribArray(g_a_tan);
    glDisableVertexAttribArray(g_a_col);

    /* ---- pasada 3: post-proceso al pbuffer ---- */
    glBindFramebuffer(GL_FRAMEBUFFER,0);
    glViewport(0,0,g_ancho,g_alto);
    glDisable(GL_DEPTH_TEST);
    glUseProgram(g_prog_p);
    glUniform1i(g_up_scene,0);
    glActiveTexture(GL_TEXTURE0); glBindTexture(GL_TEXTURE_2D,g_scene_tex);
    glBindBuffer(GL_ARRAY_BUFFER,g_quad_vbo);
    glEnableVertexAttribArray(g_ap_pos);
    glVertexAttribPointer(g_ap_pos,2,GL_FLOAT,GL_FALSE,0,0);
    glDrawArrays(GL_TRIANGLES,0,6);
    glDisableVertexAttribArray(g_ap_pos);
    glBindBuffer(GL_ARRAY_BUFFER,0);
    glEnable(GL_DEPTH_TEST);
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
        if(g_prog_s) glDeleteProgram(g_prog_s);
        if(g_prog_p) glDeleteProgram(g_prog_p);
        glDeleteTextures(DEK_NTEX,g_tex);
        glDeleteTextures(DEK_NTEX,g_nmtex);
        if(g_shadow_tex) glDeleteTextures(1,&g_shadow_tex);
        if(g_scene_tex) glDeleteTextures(1,&g_scene_tex);
        if(g_shadow_depth) glDeleteRenderbuffers(1,&g_shadow_depth);
        if(g_scene_depth) glDeleteRenderbuffers(1,&g_scene_depth);
        if(g_shadow_fbo) glDeleteFramebuffers(1,&g_shadow_fbo);
        if(g_scene_fbo) glDeleteFramebuffers(1,&g_scene_fbo);
        if(g_quad_vbo) glDeleteBuffers(1,&g_quad_vbo);
        if(g_surf!=EGL_NO_SURFACE) eglDestroySurface(g_dpy,g_surf);
        if(g_ctx!=EGL_NO_CONTEXT) eglDestroyContext(g_dpy,g_ctx);
        eglTerminate(g_dpy);
    }
    free(g_rgb); g_rgb=NULL;
    free(g_muros.v); free(g_suelos.v); free(g_techos.v);
    g_muros.v=g_suelos.v=g_techos.v=NULL;
    g_muros.n=g_suelos.n=g_techos.n=0;
    g_muros.cap=g_suelos.cap=g_techos.cap=0;
    g_geom_valida=0; g_geom_hash=0; g_rebuilds=0;
    g_dpy=EGL_NO_DISPLAY; g_ctx=EGL_NO_CONTEXT; g_surf=EGL_NO_SURFACE;
    g_prog=g_prog_s=g_prog_p=0; g_listo=0;
    g_shadow_tex=g_scene_tex=g_shadow_depth=g_scene_depth=0;
    g_shadow_fbo=g_scene_fbo=g_quad_vbo=0;
}

void dek_gpu_conecta(void){
    static const dek_gpu_t hooks = {
        dek_gpu_init, dek_gpu_disponible, dek_gpu_render, dek_gpu_rgb, dek_gpu_info
    };
    dek_gpu_engancha(&hooks);
}
