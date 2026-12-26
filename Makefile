CC ?= cc
CFLAGS ?= -std=c11 -O2 -Wall -Wextra -Wpedantic -Werror
DEBUG_CFLAGS ?= -std=c11 -g -O1 -Wall -Wextra -Wpedantic -Werror -fsanitize=address,undefined -fno-omit-frame-pointer
LDFLAGS ?=
DEBUG_LDFLAGS ?= -fsanitize=address,undefined

TARGET := build/sacco
DEBUG_TARGET := build/sacco_debug
CRYPTO_TEST := build/test_crypto
CRYPTO_TEST_DEBUG := build/test_crypto_debug
SRC := sacco.c auth_crypto.c

.PHONY: all debug test test-debug clean

all: $(TARGET)

$(TARGET): $(SRC) auth_crypto.h
	@mkdir -p build
	$(CC) $(CFLAGS) $(SRC) -o $(TARGET) $(LDFLAGS)

debug: $(DEBUG_TARGET)

$(DEBUG_TARGET): $(SRC) auth_crypto.h
	@mkdir -p build
	$(CC) $(DEBUG_CFLAGS) $(SRC) -o $(DEBUG_TARGET) $(DEBUG_LDFLAGS)

$(CRYPTO_TEST): tests/test_crypto.c auth_crypto.c auth_crypto.h
	@mkdir -p build
	$(CC) $(CFLAGS) tests/test_crypto.c auth_crypto.c -o $(CRYPTO_TEST) $(LDFLAGS)

$(CRYPTO_TEST_DEBUG): tests/test_crypto.c auth_crypto.c auth_crypto.h
	@mkdir -p build
	$(CC) $(DEBUG_CFLAGS) tests/test_crypto.c auth_crypto.c -o $(CRYPTO_TEST_DEBUG) $(DEBUG_LDFLAGS)

test: $(TARGET) $(CRYPTO_TEST)
	./$(CRYPTO_TEST)
	./tests/smoke_test.sh ./$(TARGET)

test-debug: $(DEBUG_TARGET) $(CRYPTO_TEST_DEBUG)
	./$(CRYPTO_TEST_DEBUG)
	./tests/smoke_test.sh ./$(DEBUG_TARGET)

clean:
	rm -rf build
