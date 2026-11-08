CC ?= cc
CFLAGS ?= -O3

all: tj

tj: tj.c
	$(CC) tj.c $(CFLAGS) -o tj -lm

clean:
	rm -f tj

.PHONY: all clean
