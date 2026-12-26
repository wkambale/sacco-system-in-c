CC ?= cc
CFLAGS ?= -std=c11 -O2 -Wall -Wextra -Wpedantic -Werror
DEBUG_CFLAGS ?= -std=c11 -g -O1 -Wall -Wextra -Wpedantic -Werror -fsanitize=address,undefined -fno-omit-frame-pointer
LDFLAGS ?=
DEBUG_LDFLAGS ?= -fsanitize=address,undefined

TARGET := build/sacco
DEBUG_TARGET := build/sacco_debug
SRC := sacco.c

.PHONY: all debug test test-debug clean

all: $(TARGET)

$(TARGET): $(SRC)
	@mkdir -p build
	$(CC) $(CFLAGS) $(SRC) -o $(TARGET) $(LDFLAGS)

debug: $(DEBUG_TARGET)

$(DEBUG_TARGET): $(SRC)
	@mkdir -p build
	$(CC) $(DEBUG_CFLAGS) $(SRC) -o $(DEBUG_TARGET) $(DEBUG_LDFLAGS)

test: $(TARGET)
	./tests/smoke_test.sh ./$(TARGET)

test-debug: $(DEBUG_TARGET)
	./tests/smoke_test.sh ./$(DEBUG_TARGET)

clean:
	rm -rf build
