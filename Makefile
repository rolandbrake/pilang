CC = gcc
EMCC = emcc
RELEASE_DIR ?= bin

ifeq ($(OS),Windows_NT)
EXEEXT := .exe
ifeq ($(MSYSTEM),)
USE_POWERSHELL := 1
endif
endif

ifeq ($(USE_POWERSHELL),1)
MKDIR = powershell -NoProfile -Command "New-Item -ItemType Directory -Force '$(RELEASE_DIR)' | Out-Null"
CLEAN = powershell -NoProfile -Command "Remove-Item -Force -ErrorAction SilentlyContinue '$(TARGET)', '$(WEB_TARGET)', '$(WEB_JS)', '$(WEB_WASM)', '$(WEB_DATA)', '$(WEB_FONT_TARGET)'"
else
MKDIR = mkdir -p $(RELEASE_DIR)
CLEAN = rm -f $(TARGET) $(WEB_TARGET) $(WEB_JS) $(WEB_WASM) $(WEB_DATA) $(WEB_FONT_TARGET)
endif

TARGET ?= $(RELEASE_DIR)/pilang$(EXEEXT)
WEB_TARGET ?= $(RELEASE_DIR)/pilang.html
WEB_JS ?= $(RELEASE_DIR)/pilang.js
WEB_WASM ?= $(RELEASE_DIR)/pilang.wasm
WEB_DATA ?= $(RELEASE_DIR)/pilang.data
WEB_FONT_TARGET := $(RELEASE_DIR)/resources/JetBrainsMono-Light.ttf
SHADER_HEADER := src/builtin/draw3d/generated_shaders.h
SHADER_SOURCES := src/builtin/draw3d/shaders/default.vert src/builtin/draw3d/shaders/default.frag \
	src/builtin/draw3d/shaders/mesh.vert src/builtin/draw3d/shaders/mesh.frag

CORE_SRCS := \
	src/pi_main.c \
	src/pi_token.c \
	src/pi_lex.c \
	src/pi_list.c \
	src/pi_stack.c \
	src/pi_table.c \
	src/pi_string.c \
	src/pi_value.c \
	src/pi_object.c \
	src/pi_tensor.c \
	src/pi_class.c \
	src/pi_compiler.c \
	src/pi_parser.c \
	src/pi_vm.c \
	src/common.c \
	src/pi_func.c \
	src/pi_frame.c \
	src/gc.c \
	src/pi_package.c \
	src/pi_module.c \
	src/pi_build.c

COMMON_BUILTIN_SRCS := \
	src/builtin/pi_math.c \
	src/builtin/pi_stats.c \
	src/builtin/pi_time.c \
	src/builtin/_pi_string.c \
	src/builtin/pi_io.c \
	src/builtin/pi_fs.c \
	src/builtin/pi_sys.c \
	src/builtin/pi_col.c \
	src/builtin/pi_func.c \
	src/builtin/tensor/pi_tensor.c \
	src/builtin/tensor/tn_create.c \
	src/builtin/tensor/tn_shape.c \
	src/builtin/tensor/tn_math.c \
	src/builtin/tensor/tn_nn.c \
	src/builtin/tensor/tn_random.c \
	src/builtin/tensor/tn_linalg.c \
	src/builtin/tensor/tn_reduce.c \
	src/builtin/tensor/tn_stats.c \
	src/builtin/tensor/tn_type.c \
	src/builtin/pi_type.c \
	src/builtin/pi_random.c \
	src/builtin/pi_lang.c \
	src/builtin/pi_runtime.c \
	src/builtin/pi_loon.c \
	src/builtin/pi_obj.c \
	src/builtin/pi_methods.c \
	src/builtin/pi_builtin.c

IMAGE_SRCS := \
	src/builtin/image/pi_image.c \
	src/builtin/image/pi_filters.c \
	src/builtin/image/pi_color.c

AUDIO_SRCS := \
	src/builtin/audio/pi_audio.c

NATIVE_EXTRA_SRCS := \
	src/builtin/net/pi_socket.c \
	src/builtin/pi_os.c \
	src/builtin/pi_draw.c \
	src/builtin/pi_draw3d.c \
	src/builtin/pi_plot.c \
	src/builtin/pi_plot3d.c \
	$(IMAGE_SRCS) \
	$(AUDIO_SRCS)

NATIVE_SRCS := $(CORE_SRCS) $(COMMON_BUILTIN_SRCS) $(NATIVE_EXTRA_SRCS)
WEB_SRCS := $(CORE_SRCS) $(COMMON_BUILTIN_SRCS) \
	src/builtin/pi_draw.c src/builtin/pi_plot.c src/builtin/pi_plot3d.c $(IMAGE_SRCS) $(AUDIO_SRCS)

CSTD ?= -std=c23
# WARNINGS ?= -Wall -Wextra

CPPFLAGS ?= -I.
DEBUG_CFLAGS ?=  -DDEBUG_BUILD
RELEASE_CFLAGS ?=  -O3

ifeq ($(OS),Windows_NT)
# Windows uses the checked-in static build kit. `make release` therefore
# produces a self-contained executable with no SDL DLLs.
STATIC_PREFIX ?= deps/windows-x64
ifeq ($(wildcard $(STATIC_PREFIX)/include/SDL2/SDL.h),)
$(error Missing Windows static build kit at $(STATIC_PREFIX). Clone the repository with the deps directory.)
endif
NATIVE_CPPFLAGS = $(CPPFLAGS) -I$(STATIC_PREFIX)/include
RELEASE_CFLAGS += -static
DEBUG_CFLAGS += -static
NATIVE_LDLIBS ?= \
	-L$(STATIC_PREFIX)/lib \
	-lmingw32 \
	-lSDL2main \
	-lSDL2_image \
	-lSDL2_mixer \
	-lSDL2_ttf \
	-lSDL2 \
	-lfreetype \
	-lwinpthread \
	-lwinmm \
	-lole32 \
	-loleaut32 \
	-luuid \
	-lsetupapi \
	-limm32 \
	-lversion \
	-lshlwapi \
	-lws2_32 \
	-lopengl32 \
	-lkernel32 \
	-luser32 \
	-lgdi32 \
	-ladvapi32 \
	-lshell32
else ifeq ($(shell uname -s),Linux)
# Linux uses its own checked-in static kit. The pkg-config metadata carries
# every static SDL dependency, so no shared libraries are needed in a release.
STATIC_PREFIX ?= deps/linux-x64
ifeq ($(wildcard $(STATIC_PREFIX)/include/SDL2/SDL.h),)
$(error Missing Linux static build kit at $(STATIC_PREFIX).)
endif
NATIVE_CPPFLAGS = $(CPPFLAGS) -D_POSIX_C_SOURCE=200809L -I$(STATIC_PREFIX)/include $(shell PKG_CONFIG_PATH=$(STATIC_PREFIX)/lib/pkgconfig pkg-config --cflags sdl2 SDL2_image SDL2_mixer SDL2_ttf)
RELEASE_CFLAGS += -static
DEBUG_CFLAGS += -static
NATIVE_LDLIBS ?= $(shell PKG_CONFIG_PATH=$(STATIC_PREFIX)/lib/pkgconfig pkg-config --static --libs sdl2 SDL2_image SDL2_mixer SDL2_ttf) -lm -ldl -lpthread
else
$(error Native builds are currently supported on Windows x64 and Linux x64 only.)
endif
DEBUG_LDLIBS ?= $(NATIVE_LDLIBS)

CFLAGS = $(CPPFLAGS) $(WARNINGS) $(CSTD)
NATIVE_CFLAGS = $(NATIVE_CPPFLAGS) $(WARNINGS) $(CSTD)

EMCC_FLAGS ?= \
	-s ALLOW_MEMORY_GROWTH \
	-s STACK_SIZE=1MB \
	-s MODULARIZE=1 \
	-s EXPORT_NAME=createPilang \
	-s EXPORT_ES6=1 \
	-s EXPORTED_FUNCTIONS='["_main","_set_source","_execute_source","_execute_px","_disassemble_source","_stop_execution","_pause_execution","_resume_execution"]' \
	-s EXPORTED_RUNTIME_METHODS='["ccall","cwrap","FS"]' \
	-s ASYNCIFY=1 \
	-Os \
	-s FULL_ES3=1 \
	-s OFFSCREEN_FRAMEBUFFER=1 \
	--use-port=sdl2 \
	--use-port=sdl2_image:formats=png \
	--use-port=sdl2_ttf \
	--preload-file resources/JetBrainsMono-Light.ttf@/resources/JetBrainsMono-Light.ttf \
	--shell-file index.html

.PHONY: all build dev debug release pgo-link profile web run test loon-test clean

all: build

$(RELEASE_DIR):
	$(MKDIR)

$(SHADER_HEADER): $(SHADER_SOURCES) tools/embed_shaders.py
	python tools/embed_shaders.py $@ $(SHADER_SOURCES)

ifeq ($(USE_POWERSHELL),1)
WEB_FONT_COPY = powershell -NoProfile -Command "New-Item -ItemType Directory -Force '$(RELEASE_DIR)/resources' | Out-Null; Copy-Item 'resources/JetBrainsMono-Light.ttf' '$(WEB_FONT_TARGET)' -Force"
else
WEB_FONT_COPY = mkdir -p $(RELEASE_DIR)/resources && cp resources/JetBrainsMono-Light.ttf $(WEB_FONT_TARGET)
endif

$(WEB_FONT_TARGET): resources/JetBrainsMono-Light.ttf | $(RELEASE_DIR)
	$(WEB_FONT_COPY)

debug: $(RELEASE_DIR) $(SHADER_HEADER)
	$(CC) $(NATIVE_CFLAGS) $(DEBUG_CFLAGS) -o $(TARGET) $(NATIVE_SRCS) $(DEBUG_LDLIBS)

build dev: $(RELEASE_DIR) $(SHADER_HEADER)
	$(CC) $(NATIVE_CFLAGS) $(RELEASE_CFLAGS) -o $(TARGET) $(NATIVE_SRCS) $(NATIVE_LDLIBS)

# Release: link-time + profile-guided optimization. Builds an instrumented
# binary, runs the benchmarks silently to train it, then rebuilds.
# Objects keep their source paths, so files with the same name don't collide.
PYTHON ?= python
PGO_DIR = $(RELEASE_DIR)/pgo-obj
PGO_OBJS = $(NATIVE_SRCS:%.c=$(PGO_DIR)/%.o)

$(PGO_DIR)/%.o: %.c
	@$(PYTHON) -c "import os; os.makedirs(os.path.dirname('$@'), exist_ok=True)"
	@$(CC) $(NATIVE_CFLAGS) $(RELEASE_CFLAGS) $(PGO_FLAGS) -c $< -o $@

pgo-link: $(PGO_OBJS)
	@$(CC) $(RELEASE_CFLAGS) $(PGO_FLAGS) -o $(TARGET) $(PGO_OBJS) $(NATIVE_LDLIBS)

release: $(RELEASE_DIR) $(SHADER_HEADER)
	@$(PYTHON) -c "import shutil; shutil.rmtree('$(PGO_DIR)', ignore_errors=True)"
	@$(MAKE) -s --no-print-directory pgo-link PGO_FLAGS="-flto=auto -fprofile-generate"
	@$(PYTHON) -c "import glob, os, subprocess; [subprocess.run([os.path.abspath('$(TARGET)'), f], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, check=True) for f in glob.glob('benchmark/*.pi')]"
	@$(PYTHON) -c "import glob, os; [os.remove(f) for f in glob.glob('$(PGO_DIR)/**/*.o', recursive=True)]"
	@$(MAKE) -s --no-print-directory pgo-link PGO_FLAGS="-flto=auto -fprofile-use -fprofile-partial-training -Wno-coverage-mismatch -Wno-missing-profile"
	@$(PYTHON) -c "import shutil; shutil.rmtree('$(PGO_DIR)', ignore_errors=True)"

profile: $(RELEASE_DIR) $(SHADER_HEADER)
	$(CC) $(NATIVE_CFLAGS) $(RELEASE_CFLAGS) -DPI_PROFILE_OPCODES -o $(RELEASE_DIR)/pilang-profile$(EXEEXT) $(NATIVE_SRCS) $(NATIVE_LDLIBS)

web: $(RELEASE_DIR) $(WEB_FONT_TARGET)
	$(EMCC) $(CPPFLAGS) $(EMCC_FLAGS) -o $(WEB_TARGET) $(WEB_SRCS)

run: build
	./$(TARGET)

test: build
	python tools/run_tests.py

loon-test:
	$(MAKE) build
	./$(TARGET) test/loon/basic.pi

clean:
	$(CLEAN)
