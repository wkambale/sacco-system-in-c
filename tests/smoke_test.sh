#!/usr/bin/env bash
set -euo pipefail

BIN="${1:-./build/sacco}"
if [[ ! -x "$BIN" ]]; then
    echo "Binary not found or not executable: $BIN" >&2
    exit 1
fi

ABS_BIN="$(cd "$(dirname "$BIN")" && pwd)/$(basename "$BIN")"
WORKDIR="$(mktemp -d)"
trap 'rm -rf "$WORKDIR"' EXIT

cd "$WORKDIR"

# Test 1: valid login and clean exit via menu option 7
output="$(printf 'kasacco\n7\n' | "$ABS_BIN")"
if ! grep -q "Main Menu" <<<"$output"; then
    echo "Test 1 failed: expected main menu output" >&2
    echo "$output" >&2
    exit 1
fi
if ! grep -q "Thank you for using Karugutu Sacco." <<<"$output"; then
    echo "Test 1 failed: expected clean exit message" >&2
    echo "$output" >&2
    exit 1
fi

# Test 2: wrong password followed by exit option 0
output="$(printf 'wrong\n0\n' | "$ABS_BIN")"
if ! grep -q "Wrong Password" <<<"$output"; then
    echo "Test 2 failed: expected wrong password message" >&2
    echo "$output" >&2
    exit 1
fi
if ! grep -q "Thank you for using Karugutu Sacco." <<<"$output"; then
    echo "Test 2 failed: expected clean exit after wrong password" >&2
    echo "$output" >&2
    exit 1
fi

# Test 3: create a new account and view it in the client list
output="$(printf 'kasacco\n1\n01/15/2025\n1001\nAlice\n05/20/1995\n29\nKampala\nCM95001\n0772123456\n50000\nSaving\n1\n6\n0\n' | "$ABS_BIN")"
if ! grep -q "Account Created Successfully" <<<"$output"; then
    echo "Test 3 failed: account creation message missing" >&2
    echo "$output" >&2
    exit 1
fi
if ! grep -q "Alice" <<<"$output"; then
    echo "Test 3 failed: created account missing from client list" >&2
    echo "$output" >&2
    exit 1
fi

# Test 4: oversized password must not overflow buffer
long_pass="$(printf 'A%.0s' {1..200})"
output="$(printf '%s\n0\n' "$long_pass" | "$ABS_BIN")"
if ! grep -q "Wrong Password" <<<"$output"; then
    echo "Test 4 failed: oversized password should be rejected cleanly" >&2
    echo "$output" >&2
    exit 1
fi

# Test 5: oversized name in new account must abort cleanly without overflow
long_name="$(printf 'B%.0s' {1..200})"
printf 'kasacco\n1\n01/15/2025\n2002\n%s\n' "$long_name" | "$ABS_BIN" > /dev/null

# Test 6: malformed record line must not cause an infinite loop
printf 'corrupt garbage line\n' > record.dat
output="$(printf 'kasacco\n6\n0\n' | "$ABS_BIN")"
if ! grep -q "No Records" <<<"$output"; then
    echo "Test 6 failed: malformed record should be ignored safely" >&2
    echo "$output" >&2
    exit 1
fi

echo "All smoke tests passed for $BIN"
