CC ?= cc
CFLAGS ?= -std=c11 -Wall -Wextra -Wpedantic -Werror -O2

.PHONY: all test clean
all: log-inspector

log-inspector: src/main.c
	$(CC) $(CFLAGS) src/main.c -o $@

test: log-inspector
	python3 -m unittest discover -s tests -v

clean:
	rm -f log-inspector
