CC := gcc
CFLAGS := -O3 -Wall -Wextra -Werror -std=c11 -pthread

.PHONY: all test clean

all: test_queue

test_queue: test_queue.c queue.c
	$(CC) $(CFLAGS) test_queue.c -o test_queue

test: test_queue
	@timeout 30s ./test_queue

clean:
	rm -f test_queue
