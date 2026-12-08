CC      ?= cc
CFLAGS  ?= -O2 -g
WARN    := -std=c11 -Wall -Wextra -Werror -fno-strict-aliasing
MUGFX   := ../mugfx/desktop
MU_LIB  := ../mugfx/mu_lib
INCLUDE := -Isrc -Iexternal -I$(MUGFX) -I$(MUGFX)/external/vulkan/include -I$(MU_LIB)
LIBS    := -lm -ldl -lpthread
DEPEND  := -MMD -MP

GLFW_SRC := context init input monitor platform vulkan window egl_context osmesa_context \
            null_init null_monitor null_window null_joystick \
            posix_module posix_time posix_thread posix_poll linux_joystick

ifeq ($(WAYLAND),1)
WINDOW_SYSTEM  := wayland
GLFW_SRC       += wl_init wl_monitor wl_window
GLFW_FLAGS     := -D_GLFW_WAYLAND -DHAVE_MEMFD_CREATE -Ibuild/wayland
PLATFORM_FLAGS := -DPLATFORM_NO_LIBDECOR
else
WINDOW_SYSTEM  := x11
GLFW_SRC       += x11_init x11_monitor x11_window xkb_unicode glx_context
GLFW_FLAGS     := -D_GLFW_X11
PLATFORM_FLAGS :=
endif
GLFW_OBJ := $(GLFW_SRC:%=build/glfw/%.o)

GAME_SRC := dawnlings desktop
GAME_OBJ := $(GAME_SRC:%=build/%.o)
OBJS     := $(GAME_OBJ) build/platform.o build/vk.o build/fg.o build/mu.o $(GLFW_OBJ)

all: dawnlings

dawnlings: $(OBJS)
	$(CC) $^ -o $@ $(LIBS)

build/%.o: src/%.c Makefile | build
	$(CC) $(CFLAGS) $(WARN) $(INCLUDE) $(DEPEND) -c $< -o $@

build/platform.o: $(MUGFX)/platform.c Makefile build/window-system | build
	$(CC) $(CFLAGS) $(WARN) -I$(MUGFX) -I$(MUGFX)/external/vulkan/include $(PLATFORM_FLAGS) $(DEPEND) -c $< -o $@

build/vk.o: $(MUGFX)/vk.c Makefile | build
	$(CC) $(CFLAGS) $(WARN) -I$(MUGFX) -I$(MUGFX)/external/vulkan/include -I$(MU_LIB) $(DEPEND) -c $< -o $@

build/fg.o: $(MUGFX)/fg.c $(MUGFX)/fg.h $(MUGFX)/vk.h Makefile | build
	$(CC) $(CFLAGS) $(WARN) -I$(MUGFX) -I$(MUGFX)/external/vulkan/include -I$(MU_LIB) $(DEPEND) -c $< -o $@

build/mu.o: $(MU_LIB)/mu.c Makefile | build
	$(CC) $(CFLAGS) $(WARN) $(DEPEND) -c $< -o $@

build/glfw/%.o: $(MUGFX)/external/glfw/src/%.c Makefile build/window-system | build/glfw
	$(CC) $(CFLAGS) -std=c99 -w $(GLFW_FLAGS) -D_DEFAULT_SOURCE -I$(MUGFX)/external/glfw/include $(DEPEND) -c $< -o $@

PROTOCOLS := $(patsubst $(MUGFX)/external/glfw/deps/wayland/%.xml,build/wayland/%-client-protocol,$(wildcard $(MUGFX)/external/glfw/deps/wayland/*.xml))
ifeq ($(WAYLAND),1)
$(GLFW_OBJ): | $(PROTOCOLS:%=%.h) $(PROTOCOLS:%=%-code.h)
endif

build/wayland/%-client-protocol.h: $(MUGFX)/external/glfw/deps/wayland/%.xml | build/wayland
	wayland-scanner client-header $< $@

build/wayland/%-client-protocol-code.h: $(MUGFX)/external/glfw/deps/wayland/%.xml | build/wayland
	wayland-scanner private-code $< $@

build/window-system: FORCE | build
	@echo $(WINDOW_SYSTEM) | cmp -s - $@ || echo $(WINDOW_SYSTEM) > $@

build build/glfw build/wayland:
	mkdir -p $@

run: dawnlings
	./dawnlings

shot: dawnlings
	./dawnlings --shot dawnlings_shot.png --frames 12

clean:
	rm -rf build dawnlings

FORCE:

.PHONY: all run shot clean

-include $(wildcard build/*.d build/glfw/*.d)
