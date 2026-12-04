CC      ?= gcc
CFLAGS  ?= -O2 -std=c99 -Wall -Wextra -pedantic
LDLIBS  ?= -lz -lm

## ------------------------------------------------------------------
## DOS COSAS DISTINTAS
##   el MOTOR  : pinta, mueve, colisiona, ejecuta scripts, avisa eventos
##   el JUEGO  : decide que significa un evento (llave, puerta, meta)
## El motor no lleva juego dentro. Los juegos viven en games/ y se
## enganchan con dek_reglas_engancha() al enlazarlos.
## ------------------------------------------------------------------

SRC_ENG = src/dek.c src/dek_audio.c src/dek_faces.c src/dek_nivel.c \
          src/dek_paq.c src/dek_script.c src/dek_vm.c src/dek_reglas.c \
          src/dek_camara.c src/main.c

DEC     = src/dek.h src/dek_audio.h src/dek_reglas.h src/dek_script.h src/dek_camara.h

## motor puro: caja de arena (sin reglas de juego)
OUT     = out/dek
## el kit FPS (games/fps-kit), que es una PRUEBA del motor
OUT_J   = out/dek-clasico
## The Backrooms, que es un JUEGO de verdad sobre el mismo motor
OUT_B   = out/dek-backrooms

all: $(OUT) $(OUT_J)

## Anclajes: el main decide que juego hay por SIMBOLO DEBIL al enlazar, asi
## que un binario viejo reutilizado contesta con las reglas de otro juego
## (paso: dek-backrooms --test corria las pruebas del clasico). Cada binario
## depende de su fichero de juego para que make lo recompile siempre.
$(OUT):   $(SRC_ENG) $(DEC)
$(OUT_J): $(SRC_ENG) games/fps-kit/reglas-fps.c $(DEC)
$(OUT_B): $(SRC_ENG) games/backrooms/reglas-backrooms.c $(DEC)

$(OUT): $(SRC_ENG) $(DEC)
	@mkdir -p out
	$(CC) $(CFLAGS) -I src -o $(OUT) $(SRC_ENG) $(LDLIBS)

$(OUT_J): $(SRC_ENG) games/fps-kit/reglas-fps.c $(DEC)
	@mkdir -p out
	$(CC) $(CFLAGS) -I src -o $(OUT_J) $(SRC_ENG) games/fps-kit/reglas-fps.c $(LDLIBS)

$(OUT_B): $(SRC_ENG) games/backrooms/reglas-backrooms.c $(DEC)
	@mkdir -p out
	$(CC) $(CFLAGS) -I src -o $(OUT_B) $(SRC_ENG) games/backrooms/reglas-backrooms.c $(LDLIBS)

juego: $(OUT_J)
backrooms: $(OUT_B)
juegos: $(OUT_J) $(OUT_B)

test: $(OUT) $(OUT_J) $(OUT_B)
	@echo "== motor puro (caja de arena) ==" && ./$(OUT) --test
	@echo "== juego clasico sobre el motor ==" && ./$(OUT_J) --test
	@echo "== The Backrooms ==" && ./$(OUT_B) --test

bench: $(OUT_J)
	@./$(OUT_J) --bench

frames: $(OUT_J)
	@cd out && ./dek-clasico >/dev/null && echo "PPM escritos en out/"

audio: $(OUT_J)
	@cd out && ./dek-clasico --audio sonidos.wav

imagenes: $(OUT_J)
	@cd out && ./dek-clasico --galeria && ./dek-clasico --nivel

## ------------------------------------------------------------------
## BACKEND GPU (Fase B): OpenGL ES 2 headless. No forma parte de `make
## test` (que sigue siendo software puro y verde sin GPU). Se prueba aparte
## con `make test-gpu`, que usa llvmpipe si no hay GPU real.
## ------------------------------------------------------------------
SRC_ENG_NM = src/dek.c src/dek_audio.c src/dek_faces.c src/dek_nivel.c \
             src/dek_paq.c src/dek_script.c src/dek_vm.c src/dek_reglas.c \
             src/dek_camara.c
GPU_LIBS = -lEGL -lGLESv2
OUT_GPU  = out/gpu_test
OUT_GI   = out/gpu_integracion
OUT_B3   = out/gpu_b3
OUT_JG   = out/dek-clasico-gpu
OUT_BG   = out/dek-backrooms-gpu

$(OUT_GPU): $(SRC_ENG_NM) src/dek_gpu.c herramientas/gpu_test.c $(DEC) src/dek_gpu.h
	@mkdir -p out
	$(CC) $(CFLAGS) -I src -o $(OUT_GPU) $(SRC_ENG_NM) src/dek_gpu.c herramientas/gpu_test.c $(LDLIBS) $(GPU_LIBS)

## integracion: el juego clasico real (HUD + enemigos) sobre el mundo GPU
$(OUT_GI): $(SRC_ENG_NM) src/dek_gpu.c herramientas/gpu_integracion.c games/fps-kit/reglas-fps.c $(DEC) src/dek_gpu.h
	@mkdir -p out
	$(CC) $(CFLAGS) -I src -o $(OUT_GI) $(SRC_ENG_NM) src/dek_gpu.c herramientas/gpu_integracion.c games/fps-kit/reglas-fps.c $(LDLIBS) $(GPU_LIBS)

## B3: cache de geometria + linterna dinamica + riqueza tonal
$(OUT_B3): $(SRC_ENG_NM) src/dek_gpu.c herramientas/gpu_b3.c $(DEC) src/dek_gpu.h
	@mkdir -p out
	$(CC) $(CFLAGS) -I src -o $(OUT_B3) $(SRC_ENG_NM) src/dek_gpu.c herramientas/gpu_b3.c $(LDLIBS) $(GPU_LIBS)

## el juego clasico enlazado con el backend GPU: ./out/dek-clasico-gpu --gpu
$(OUT_JG): $(SRC_ENG) src/dek_gpu.c games/fps-kit/reglas-fps.c $(DEC) src/dek_gpu.h
	@mkdir -p out
	$(CC) $(CFLAGS) -I src -o $(OUT_JG) $(SRC_ENG) src/dek_gpu.c games/fps-kit/reglas-fps.c $(LDLIBS) $(GPU_LIBS)

## The Backrooms con GPU (linterna dinamica): ./out/dek-backrooms-gpu --gpu
$(OUT_BG): $(SRC_ENG) src/dek_gpu.c games/backrooms/reglas-backrooms.c $(DEC) src/dek_gpu.h
	@mkdir -p out
	$(CC) $(CFLAGS) -I src -o $(OUT_BG) $(SRC_ENG) src/dek_gpu.c games/backrooms/reglas-backrooms.c $(LDLIBS) $(GPU_LIBS)

gpu: $(OUT_GPU) $(OUT_GI) $(OUT_B3) $(OUT_JG) $(OUT_BG)

test-gpu: $(OUT_GPU) $(OUT_GI) $(OUT_B3)
	@echo "== backend GPU (headless) =="
	@XDG_RUNTIME_DIR=/tmp LIBGL_ALWAYS_SOFTWARE=1 ./$(OUT_GPU) --ppm out/gpu.ppm
	@echo "== integracion GPU (mundo GPU + HUD software) =="
	@XDG_RUNTIME_DIR=/tmp LIBGL_ALWAYS_SOFTWARE=1 ./$(OUT_GI)
	@echo "== B3 (cache + linterna + normales) =="
	@XDG_RUNTIME_DIR=/tmp LIBGL_ALWAYS_SOFTWARE=1 ./$(OUT_B3)

clean:
	rm -rf out

.PHONY: all test bench frames audio imagenes clean juego backrooms juegos gpu test-gpu
