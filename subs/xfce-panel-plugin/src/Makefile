CC ?= gcc
PKGS = libxfce4panel-2.0 gtk+-3.0 glib-2.0
CFLAGS ?= -O2 -Wall -Wextra -fPIC $(shell pkg-config --cflags $(PKGS))
LDFLAGS ?= -shared $(shell pkg-config --libs $(PKGS))

all: ../output/libpi-status.so

../output/libpi-status.so: pi-status.c
	mkdir -p ../output && $(CC) $(CFLAGS) -o $@ $< $(LDFLAGS)

clean:
	rm -f ../output/libpi-status.so

.PHONY: all clean
