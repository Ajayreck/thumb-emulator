CFLAGS = -std=c11 -Wall -Wextra -O2

all: emulator

emulator: main.c cpu.c cpu.h
	$(CC) $(CFLAGS) -o $@ main.c cpu.c

run_tests: test.c cpu.c cpu.h
	$(CC) $(CFLAGS) -g -o $@ test.c cpu.c

test: run_tests
	./run_tests

clean:
	rm -f emulator run_tests

.PHONY: all test clean
