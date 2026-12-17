# Makefile
#
# By Jv3xz0
#
# 03-19-2000

CC ?= cc
CFLAGS ?= -std=gnu11 -O2 -g -Wall -Wextra -Wno-format-truncation -D_GNU_SOURCE
SRC := $(wildcard src/*.c)
LIB := $(filter-out src/main.c,$(SRC))

host: build/jxdaemon

build/jxdaemon: $(SRC) src/jx.h
	@mkdir -p build
	$(CC) $(CFLAGS) $(SRC) -o $@ -lm

build/jxdaemon-asan: $(SRC) src/jx.h
	@mkdir -p build
	$(CC) $(CFLAGS) -fsanitize=address,undefined -fno-omit-frame-pointer $(SRC) -o $@ -lm

build/unit: tests/unit.c $(LIB) src/jx.h
	@mkdir -p build
	$(CC) $(CFLAGS) -fsanitize=address,undefined -fno-omit-frame-pointer -Isrc tests/unit.c $(LIB) -o $@ -lm

test: build/unit build/jxdaemon-asan
	build/unit
	python3 tests/e2e.py build/jxdaemon-asan
	python3 tests/profiler.py build/jxdaemon-asan
	python3 tests/service.py build/jxdaemon-asan
	python3 tests/package.py

clean:
	rm -rf build
