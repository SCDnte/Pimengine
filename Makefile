# Makefile -- Tsukimis Basics en Linux con raylib (backend platform_raylib.c)
#
#   make                  compila ./tsukimis_basics
#   make run              compila y ejecuta (desde esta carpeta, para que
#                         encuentre assets/ y maps/)
#   make clean            borra build/ y el ejecutable
#
# Variables utiles:
#   make RAYLIB_DIR=~/raylib/src   raylib compilada a mano (raylib.h + libraylib.a)
#   make STATIC=1                  pide a pkg-config los flags de enlace estatico
#   make CC=clang                  otro compilador
#   make DEBUG=1                   -O0 -g y AddressSanitizer
#
# Los .o van a build/linux/ a proposito: en esta carpeta ya hay .o de Windows
# (collision.o, game.o...) y un make normal los daria por buenos y fallaria
# al enlazar.
#
# Dependencias (Debian/Ubuntu):  sudo apt install build-essential pkg-config
# y raylib (libraylib-dev si tu distro la trae, o compilarla desde github).
# Con raylib compilada a mano se necesitan ademas libgl1-mesa-dev y libx11-dev.

BIN   := tsukimis_basics
BUILD := build/linux

# Codigo portable + backend raylib. Para Wii usa Makefile.wii (platform_wii.c).
SRC := main.c game.c objects.c map.c collision.c editor.c \
       platform_common.c platform_raylib.c
OBJ := $(SRC:%.c=$(BUILD)/%.o)
DEP := $(OBJ:.o=.d)

CC       ?= cc
CFLAGS   ?= -O2
CFLAGS   += -std=gnu99 -Wall -DPLATFORM_BACKEND_RAYLIB -MMD -MP
LDLIBS   += -lm

ifdef DEBUG
CFLAGS   := -O0 -g -fsanitize=address -std=gnu99 -Wall -DPLATFORM_BACKEND_RAYLIB -MMD -MP
LDFLAGS  += -fsanitize=address
endif

# --- raylib: pkg-config > RAYLIB_DIR > libs del sistema ---
PKG_FLAGS := $(if $(STATIC),--static,)
ifdef RAYLIB_DIR
  CFLAGS  += -I$(RAYLIB_DIR)
  LDFLAGS += -L$(RAYLIB_DIR)
  LDLIBS  += -lraylib -lGL -lpthread -ldl -lrt -lX11
else ifeq ($(shell pkg-config --exists raylib 2>/dev/null && echo yes),yes)
  CFLAGS  += $(shell pkg-config --cflags raylib)
  LDLIBS  += $(shell pkg-config --libs $(PKG_FLAGS) raylib)
else
  LDLIBS  += -lraylib -lGL -lpthread -ldl -lrt -lX11
endif

.PHONY: all run clean

all: $(BIN)

$(BIN): $(OBJ)
	$(CC) $(OBJ) -o $@ $(LDFLAGS) $(LDLIBS)

$(BUILD)/%.o: %.c
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -c $< -o $@

run: $(BIN)
	./$(BIN)

clean:
	rm -rf build $(BIN)

-include $(DEP)
