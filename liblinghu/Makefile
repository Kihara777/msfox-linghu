CC      ?= cc
PREFIX  ?= /usr/local
CFLAGS  ?= -O2 -g -Wall -Wextra -std=gnu11 -fPIC
CPPFLAGS += -Iinclude -Isrc
GST_CFLAGS := $(shell pkg-config --cflags gstreamer-1.0 gstreamer-app-1.0 2>/dev/null)
GIO_CFLAGS := $(shell pkg-config --cflags gio-2.0 2>/dev/null)
GST_LIBS := $(shell pkg-config --libs gstreamer-1.0 gstreamer-app-1.0 2>/dev/null)
GIO_LIBS := $(shell pkg-config --libs gio-2.0 2>/dev/null)
CRYPTO_LIBS := -lcrypto
CPPFLAGS += $(GST_CFLAGS) $(GIO_CFLAGS)

SRCS := $(wildcard src/*.c)
OBJS := $(patsubst src/%.c,build/%.o,$(SRCS))

all: build/liblinghu.so build/llsmoke

build:
	mkdir -p build

build/%.o: src/%.c include/linghu.h src/linghu_internal.h | build
	$(CC) $(CPPFLAGS) $(CFLAGS) -c $< -o $@

build/liblinghu.so: $(OBJS)
	$(CC) -shared -Wl,--no-undefined -o $@ $(OBJS) $(GST_LIBS) $(CRYPTO_LIBS) $(GIO_LIBS)

build/llsmoke: tests/smoke.c build/liblinghu.so | build
	$(CC) $(CPPFLAGS) $(CFLAGS) $< -o $@ -Lbuild -llinghu -Wl,-rpath,'$$ORIGIN'

build/llunit: tests/unit.c build/liblinghu.so | build
	$(CC) $(CPPFLAGS) $(CFLAGS) $< -o $@ -Lbuild -llinghu -Wl,-rpath,'$$ORIGIN'

check-unit: build/llunit
	./build/llunit

check: build/llsmoke build/llunit
	./build/llunit
	./build/llsmoke

install: build/liblinghu.so
	install -Dm755 build/liblinghu.so $(DESTDIR)$(PREFIX)/lib/liblinghu.so
	install -Dm644 include/linghu.h $(DESTDIR)$(PREFIX)/include/linghu.h

clean:
	rm -rf build

.PHONY: all check install clean
