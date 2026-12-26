CC ?= cc
CFLAGS ?= -std=c11 -O2 -Wall -Wextra -Wpedantic -Werror -Isrc
DEBUG_CFLAGS ?= -std=c11 -g -O1 -Wall -Wextra -Wpedantic -Werror -Isrc -fsanitize=address,undefined -fno-omit-frame-pointer
LDFLAGS ?=
DEBUG_LDFLAGS ?= -fsanitize=address,undefined

CORE_SRCS := src/account.c src/validation.c src/interest.c src/auth_crypto.c src/audit.c src/storage.c src/ledger.c
APP_SRCS := $(CORE_SRCS) src/auth.c src/ui.c src/main.c
HEADERS := src/account.h src/validation.h src/interest.h src/auth_crypto.h src/audit.h src/storage.h src/ledger.h src/auth.h src/ui.h

TARGET := build/sacco
DEBUG_TARGET := build/sacco_debug
CRYPTO_TEST := build/test_crypto
CRYPTO_TEST_DEBUG := build/test_crypto_debug
CORE_TEST := build/test_core
CORE_TEST_DEBUG := build/test_core_debug

.PHONY: all debug test test-debug typography clean

all: $(TARGET)

$(TARGET): $(APP_SRCS) $(HEADERS)
	@mkdir -p build
	$(CC) $(CFLAGS) $(APP_SRCS) -o $(TARGET) $(LDFLAGS)

debug: $(DEBUG_TARGET)

$(DEBUG_TARGET): $(APP_SRCS) $(HEADERS)
	@mkdir -p build
	$(CC) $(DEBUG_CFLAGS) $(APP_SRCS) -o $(DEBUG_TARGET) $(DEBUG_LDFLAGS)

$(CRYPTO_TEST): tests/test_crypto.c src/auth_crypto.c src/auth_crypto.h
	@mkdir -p build
	$(CC) $(CFLAGS) tests/test_crypto.c src/auth_crypto.c -o $(CRYPTO_TEST) $(LDFLAGS)

$(CRYPTO_TEST_DEBUG): tests/test_crypto.c src/auth_crypto.c src/auth_crypto.h
	@mkdir -p build
	$(CC) $(DEBUG_CFLAGS) tests/test_crypto.c src/auth_crypto.c -o $(CRYPTO_TEST_DEBUG) $(DEBUG_LDFLAGS)

$(CORE_TEST): tests/test_core.c $(CORE_SRCS) $(HEADERS)
	@mkdir -p build
	$(CC) $(CFLAGS) tests/test_core.c $(CORE_SRCS) -o $(CORE_TEST) $(LDFLAGS)

$(CORE_TEST_DEBUG): tests/test_core.c $(CORE_SRCS) $(HEADERS)
	@mkdir -p build
	$(CC) $(DEBUG_CFLAGS) tests/test_core.c $(CORE_SRCS) -o $(CORE_TEST_DEBUG) $(DEBUG_LDFLAGS)

typography:
	python3 ./tests/check_typography.py

test: $(TARGET) $(CRYPTO_TEST) $(CORE_TEST) typography
	./$(CRYPTO_TEST)
	./$(CORE_TEST)
	./tests/smoke_test.sh ./$(TARGET)

test-debug: $(DEBUG_TARGET) $(CRYPTO_TEST_DEBUG) $(CORE_TEST_DEBUG)
	./$(CRYPTO_TEST_DEBUG)
	./$(CORE_TEST_DEBUG)
	./tests/smoke_test.sh ./$(DEBUG_TARGET)

clean:
	rm -rf build
