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
          src/main.c

DEC     = src/dek.h src/dek_audio.h src/dek_reglas.h src/dek_script.h

## motor puro: caja de arena (sin reglas de juego)
OUT     = out/dek
## el juego clasico, que es una PRUEBA del motor
OUT_J   = out/dek-clasico
## The Backrooms, que es un JUEGO de verdad sobre el mismo motor
OUT_B   = out/dek-backrooms

all: $(OUT) $(OUT_J)

$(OUT): $(SRC_ENG) $(DEC)
	@mkdir -p out
	$(CC) $(CFLAGS) -I src -o $(OUT) $(SRC_ENG) $(LDLIBS)

$(OUT_J): $(SRC_ENG) games/reglas-clasico.c $(DEC)
	@mkdir -p out
	$(CC) $(CFLAGS) -I src -o $(OUT_J) $(SRC_ENG) games/reglas-clasico.c $(LDLIBS)

$(OUT_B): $(SRC_ENG) games/backrooms/reglas-backrooms.c $(DEC)
	@mkdir -p out
	$(CC) $(CFLAGS) -I src -o $(OUT_B) $(SRC_ENG) games/backrooms/reglas-backrooms.c $(LDLIBS)

juego: $(OUT_J)
backrooms: $(OUT_B)
juegos: $(OUT_J) $(OUT_B)

test: $(OUT_J)
	@echo "== motor puro (caja de arena) ==" && ./$(OUT) --test
	@echo "== juego clasico sobre el motor ==" && ./$(OUT_J) --test

bench: $(OUT_J)
	@./$(OUT_J) --bench

frames: $(OUT_J)
	@cd out && ./dek-clasico >/dev/null && echo "PPM escritos en out/"

audio: $(OUT_J)
	@cd out && ./dek-clasico --audio sonidos.wav

imagenes: $(OUT_J)
	@cd out && ./dek-clasico --galeria && ./dek-clasico --nivel

clean:
	rm -rf out

.PHONY: all test bench frames audio imagenes clean juego backrooms juegos
