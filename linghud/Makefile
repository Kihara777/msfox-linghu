CC ?= cc
PREFIX ?= /usr/local
CFLAGS ?= -O2 -g -Wall -Wextra -std=gnu11
LINGHU_INC ?= ../liblinghu/include
LIBDIR ?= ../liblinghu/build
RPATH ?= -Wl,-rpath,'$$ORIGIN/../../liblinghu/build'

all: build/linghud build/llctl

build:
	mkdir -p build

build/linghud: linghud.c | build
	$(CC) $(CFLAGS) -I$(LINGHU_INC) $< -o $@ -L$(LIBDIR) -llinghu $(RPATH) -lpthread

build/llctl: llctl.c | build
	$(CC) $(CFLAGS) $< -o $@

install: build/linghud build/llctl
	install -Dm755 build/linghud $(DESTDIR)$(PREFIX)/libexec/linghud
	install -Dm755 build/llctl $(DESTDIR)$(PREFIX)/bin/llctl

clean:
	rm -rf build
.PHONY: all install clean
