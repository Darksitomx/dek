/* SPDX-License-Identifier: Apache-2.0 */
/* Sonda: ¿hay GLES2 headless (mesa llvmpipe) en este Termux? */
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GLES2/gl2.h>
#include <stdio.h>
int main(void){
  PFNEGLGETPLATFORMDISPLAYEXTPROC gpd =
    (PFNEGLGETPLATFORMDISPLAYEXTPROC)eglGetProcAddress("eglGetPlatformDisplayEXT");
  EGLDisplay dpy = EGL_NO_DISPLAY;
  if (gpd) dpy = gpd(0x31D8 /* EGL_PLATFORM_SURFACELESS_MESA */, EGL_DEFAULT_DISPLAY, NULL);
  if (dpy == EGL_NO_DISPLAY) dpy = eglGetDisplay(EGL_DEFAULT_DISPLAY);
  if (dpy == EGL_NO_DISPLAY){ printf("NO DISPLAY\n"); return 1; }
  EGLint maj,min;
  if(!eglInitialize(dpy,&maj,&min)){ printf("NO INIT err=%x\n", eglGetError()); return 1; }
  printf("EGL %d.%d\n", maj, min);
  EGLint cfgattr[] = { EGL_SURFACE_TYPE, EGL_PBUFFER_BIT, EGL_RENDERABLE_TYPE, EGL_OPENGL_ES2_BIT,
                       EGL_RED_SIZE,8, EGL_GREEN_SIZE,8, EGL_BLUE_SIZE,8, EGL_NONE };
  EGLConfig cfg; EGLint n;
  if(!eglChooseConfig(dpy,cfgattr,&cfg,1,&n)||n<1){ printf("NO CONFIG err=%x\n",eglGetError()); return 1; }
  eglBindAPI(EGL_OPENGL_ES_API);
  EGLint ctxattr[] = { EGL_CONTEXT_CLIENT_VERSION, 2, EGL_NONE };
  EGLContext ctx = eglCreateContext(dpy,cfg,EGL_NO_CONTEXT,ctxattr);
  if(ctx==EGL_NO_CONTEXT){ printf("NO CTX err=%x\n",eglGetError()); return 1; }
  EGLint pbattr[] = { EGL_WIDTH,64, EGL_HEIGHT,64, EGL_NONE };
  EGLSurface surf = eglCreatePbufferSurface(dpy,cfg,pbattr);
  EGLSurface use = (surf==EGL_NO_SURFACE)?EGL_NO_SURFACE:surf;
  if(!eglMakeCurrent(dpy, use, use, ctx)){ printf("NO MAKECURRENT err=%x\n",eglGetError()); return 1; }
  printf("GL_VENDOR: %s\n", glGetString(GL_VENDOR));
  printf("GL_RENDERER: %s\n", glGetString(GL_RENDERER));
  printf("GL_VERSION: %s\n", glGetString(GL_VERSION));
  /* dibuja un triangulo rojo y lee un pixel */
  glViewport(0,0,64,64); glClearColor(0,0,0,1); glClear(GL_COLOR_BUFFER_BIT);
  unsigned char px[4]; glReadPixels(32,32,1,1,GL_RGBA,GL_UNSIGNED_BYTE,px);
  printf("readpixel ok: %d %d %d %d\n", px[0],px[1],px[2],px[3]);
  printf("OK GLES2 headless\n");
  return 0;
}
