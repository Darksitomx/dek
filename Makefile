CC      ?= gcc
CFLAGS  ?= -O2 -std=c99 -Wall -Wextra -pedantic
LDLIBS  ?= -lz -lm

SRC = src/dek.c src/dek_audio.c src/dek_faces.c src/dek_nivel.c src/dek_paq.c src/dek_script.c src/dek_vm.c src/main.c
OUT = out/dek

all: $(OUT)

$(OUT): $(SRC) src/dek.h src/dek_audio.h
	@mkdir -p out
	$(CC) $(CFLAGS) -o $(OUT) $(SRC) $(LDLIBS)

test: $(OUT)
	@cd out && ./dek --test

bench: $(OUT)
	@cd out && ./dek --bench

frames: $(OUT)
	@cd out && ./dek >/dev/null && echo "PPM escritos en out/"

audio: $(OUT)
	@cd out && ./dek --audio sonidos.wav

imagenes: $(OUT)
	@cd out && ./dek --galeria && ./dek --nivel

clean:
	rm -rf out

.PHONY: all test bench frames audio imagenes clean
