# Linux test build (SDL2): make, then  FNAF_DATA=fnafworld_data/game/ ./fnafworld
# Headless testing: FNAF_HEADLESS=1 FNAF_SCRIPT=script.txt FNAF_RUNMS=30000 ./fnafworld  (see README)
CXX ?= g++
CC  ?= gcc
SDL_CFLAGS ?= $(shell pkg-config --cflags sdl2)
SDL_LIBS   ?= $(shell pkg-config --libs sdl2)
SRC = src/ccn.cpp src/run.cpp src/run_ev.cpp src/ext.cpp src/plat_sdl.cpp
CXXFLAGS = -O2 -g -std=c++17 -Isrc -Ithird/stb $(SDL_CFLAGS) -Wno-unused-result -Wno-narrowing

fnafworld: $(SRC) src/*.hpp stbv.o
	$(CXX) $(CXXFLAGS) $(SRC) stbv.o -o $@ $(SDL_LIBS) -lpthread -lm

stbv.o: src/stbv.c
	$(CC) -O2 -Ithird/stb -c $< -o $@

clean:
	rm -f fnafworld stbv.o
