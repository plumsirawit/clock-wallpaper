P := $(shell pkg-config --variable=pkgdatadir wayland-protocols)
XML := protocols/wlr-layer-shell-unstable-v1.xml $(P)/stable/viewporter/viewporter.xml $(P)/staging/fractional-scale/fractional-scale-v1.xml $(P)/stable/xdg-shell/xdg-shell.xml
LIBS := wayland-client wayland-egl egl glesv2 libpng
CFLAGS += -std=gnu2x -O2 -Wall -Wextra $(shell pkg-config --cflags $(LIBS)) -Ibuild
N := $(notdir $(basename $(XML)))
vpath %.xml $(sort $(dir $(XML)))

clock-wallpaper: src/main.c $(N:%=build/%.h) $(N:%=build/%.c)
	$(CC) $(CFLAGS) -o $@ src/main.c $(N:%=build/%.c) $(shell pkg-config --libs $(LIBS)) -lm
build/%.h: %.xml ; @mkdir -p build; wayland-scanner client-header $< $@
build/%.c: %.xml ; @mkdir -p build; wayland-scanner private-code $< $@
clean: ; rm -rf build clock-wallpaper
.PHONY: clean
