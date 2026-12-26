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

file_mode() {
    if [[ "$(uname -s)" == "Darwin" ]]; then
        stat -f '%Lp' "$1"
    else
        stat -c '%a' "$1"
    fi
}

# Test 0: command-line options --help, --version, unknown flag, and --data-dir
output="$("$ABS_BIN" --help)"
if ! grep -q -- "--data-dir" <<<"$output" || ! grep -q -- "--version" <<<"$output"; then
    echo "Test 0 failed: --help output incomplete" >&2
    exit 1
fi
output="$("$ABS_BIN" --version)"
if ! grep -q "version 2.0.0" <<<"$output"; then
    echo "Test 0 failed: --version output missing version" >&2
    exit 1
fi
set +e
"$ABS_BIN" --bogus > /dev/null 2>&1
bad_status=$?
set -e
if [[ $bad_status -eq 0 ]]; then
    echo "Test 0 failed: unknown option should exit non-zero" >&2
    exit 1
fi

CUSTOM_DIR="$WORKDIR/custom_data"
PASS1="strong-pass-123"
PASS2="rotated-pass-456"

# Test 1: first-run setup using --data-dir creates owner-only dir and salted password hash
output="$(printf 'short\n%s\nwrong-confirm\n%s\n%s\n9\n' "$PASS1" "$PASS1" "$PASS1" | "$ABS_BIN" --data-dir "$CUSTOM_DIR")"
if ! grep -q "minimum 8 characters" <<<"$output" || ! grep -q "Password saved securely." <<<"$output"; then
    echo "Test 1 failed: setup checks failed" >&2
    echo "$output" >&2
    exit 1
fi
if [[ "$(file_mode "$CUSTOM_DIR")" != "700" ]]; then
    echo "Test 1 failed: expected data dir mode 700" >&2
    exit 1
fi
if [[ -e password.dat ]]; then
    echo "Test 1 failed: password.dat leaked into cwd instead of --data-dir" >&2
    exit 1
fi
if [[ ! -f "$CUSTOM_DIR/password.dat" ]] || grep -q "$PASS1" "$CUSTOM_DIR/password.dat"; then
    echo "Test 1 failed: password.dat missing or contains plaintext" >&2
    exit 1
fi
if ! grep -q '^v1:100000:[0-9a-f]\{32\}:[0-9a-f]\{64\}$' "$CUSTOM_DIR/password.dat"; then
    echo "Test 1 failed: unexpected password.dat format" >&2
    exit 1
fi
if [[ "$(file_mode "$CUSTOM_DIR/password.dat")" != "600" ]]; then
    echo "Test 1 failed: expected password.dat mode 600" >&2
    exit 1
fi

cd "$CUSTOM_DIR"

# Test 2: valid login and clean exit via menu option 9
output="$(printf '%s\n9\n' "$PASS1" | "$ABS_BIN")"
if ! grep -q "Main menu:" <<<"$output" || ! grep -q "Thank you for using Karugutu Sacco." <<<"$output"; then
    echo "Test 2 failed: expected main menu and clean exit" >&2
    exit 1
fi

# Test 3: 3 wrong passwords trigger lockout and non-zero exit
set +e
output="$(printf 'bad1\nbad2\nbad3\n' | "$ABS_BIN")"
status=$?
set -e
if [[ $status -eq 0 ]] || ! grep -q "Too many failed attempts." <<<"$output"; then
    echo "Test 3 failed: expected lockout and non-zero exit" >&2
    exit 1
fi

# Test 3b: operations before record.dat exists must not crash
for opt in 2 3 4 5; do
    output="$(printf '%s\n%s\n9\n' "$PASS1" "$opt" | "$ABS_BIN")"
    if ! grep -q "No records found yet." <<<"$output"; then
        echo "Test 3b failed: missing friendly message for option $opt" >&2
        exit 1
    fi
done
output="$(printf '%s\n6\n1\n' "$PASS1" | "$ABS_BIN")"
if ! grep -q "No records found." <<<"$output"; then
    echo "Test 3b failed: missing friendly message for empty client list" >&2
    exit 1
fi

# Test 4: create account with yyyy-mm-dd date, automatic id (0 -> 1001), multi-word name and address
output="$(printf '%s\n1\n2025-01-15\n0\nAlice Nakato\n1995-05-20\n29\nPlot 12 Kampala Road\nCM95001\n0772123456\n50000\n1\n0\n6\n1\n' "$PASS1" | "$ABS_BIN")"
if ! grep -q "Assigned account number: 1001" <<<"$output"; then
    echo "Test 4 failed: automatic account number not assigned" >&2
    exit 1
fi
if ! grep -q "Alice Nakato" <<<"$output" || ! grep -q "Plot 12 Kampala Road" <<<"$output" || ! grep -q "Total balance (Ugx): 50000" <<<"$output"; then
    echo "Test 4 failed: table row or total footer missing" >&2
    echo "$output" >&2
    exit 1
fi
if [[ "$(head -n 1 record.dat)" != "sacco_db_v2" ]]; then
    echo "Test 4 failed: missing sacco_db_v2 header" >&2
    exit 1
fi
if [[ "$(file_mode record.dat)" != "600" ]] || [[ "$(file_mode transactions.tsv)" != "600" ]]; then
    echo "Test 4 failed: expected record.dat and transactions.tsv mode 600" >&2
    exit 1
fi

# Test 4b: deposit date preserved in yyyy-mm-dd and fixed account blocks transactions
printf '%s\n1\n2025-03-15\n1002\nBob\n1990-02-10\n35\nMbarara\nCM90002\n0782123456\n100000\n3\n1\n' "$PASS1" | "$ABS_BIN" > /dev/null
output="$(printf '%s\n4\n1\n1002\n1\n' "$PASS1" | "$ABS_BIN")"
if ! grep -q "Date of deposit: 2025-03-15" <<<"$output"; then
    echo "Test 4b failed: deposit date mismatch or overwritten" >&2
    echo "$output" >&2
    exit 1
fi
output="$(printf '%s\n3\n1002\n6\n1\n' "$PASS1" | "$ABS_BIN")"
if ! grep -q "fixed accounts" <<<"$output" || ! grep -q "Alice Nakato" <<<"$output" || ! grep -q "Bob" <<<"$output"; then
    echo "Test 4b failed: fixed account guard or record preservation failed" >&2
    exit 1
fi
if compgen -G "*.tmp.*" > /dev/null || [[ -e new.dat ]]; then
    echo "Test 4b failed: leftover temporary file found" >&2
    exit 1
fi

# Test 4b2: shared name search shows all matching accounts
printf '%s\n1\n2025-04-01\n1005\nAlice Nakato\n1992-06-10\n32\nEntebbe\nCM92005\n0701111222\n25000\n2\n1\n' "$PASS1" | "$ABS_BIN" > /dev/null
output="$(printf '%s\n4\n2\nAlice Nakato\n1\n' "$PASS1" | "$ABS_BIN")"
if ! grep -q "Account no.: 1001" <<<"$output" || ! grep -q "Account no.: 1005" <<<"$output"; then
    echo "Test 4b2 failed: name search did not show all matching accounts" >&2
    exit 1
fi

# Test 4b3: transfer, interest posting, statement, name edit, close, summary, csv export
output="$(printf '%s\n3\n1001\n3\n1005\n10000\n0\n3\n1001\n4\n0\n7\n2\n1001\n0\n7\n2\n1005\n1\n' "$PASS1" | "$ABS_BIN")"
if ! grep -q "Transfer successful. New source balance (Ugx): 40000" <<<"$output" ||
   ! grep -q "Posted interest (Ugx): 267. New balance (Ugx): 40267" <<<"$output" ||
   ! grep -q "transfer_out" <<<"$output" || ! grep -q "transfer_in" <<<"$output" || ! grep -q "interest" <<<"$output"; then
    echo "Test 4b3 failed: transfer, interest, or statement mismatch" >&2
    echo "$output" >&2
    exit 1
fi
output="$(printf '%s\n2\n1005\n3\nAlice Okello\n0\n2\n1005\n4\n0\n3\n1005\n2\n35000\n0\n2\n1005\n4\ny\n0\n3\n1005\n9\n' "$PASS1" | "$ABS_BIN")"
if ! grep -q "balance must be zero before closing" <<<"$output" ||
   ! grep -q "Account closed and archived." <<<"$output" ||
   ! grep -q "not allowed on closed accounts" <<<"$output"; then
    echo "Test 4b3 failed: close or closed-account guard failed" >&2
    exit 1
fi
output="$(printf '%s\n7\n1\n0\n7\n3\n1\n' "$PASS1" | "$ABS_BIN")"
if ! grep -q "Total accounts: 3 (active: 2, closed: 1)" <<<"$output" ||
   ! grep -q "Exported report to" <<<"$output" ||
   [[ ! -f accounts_export.csv ]] ||
   [[ "$(file_mode accounts_export.csv)" != "600" ]] ||
   ! grep -q "Alice Okello" accounts_export.csv; then
    echo "Test 4b3 failed: summary or csv export invalid" >&2
    exit 1
fi
printf '%s\n5\n1005\ny\n1\n' "$PASS1" | "$ABS_BIN" > /dev/null

# Test 4c: validation rejects bad dates, bad amounts, overdrafts, invalid choices, delete cancel
output="$(printf '%s\n1\n2025-02-29\n9\n' "$PASS1" | "$ABS_BIN")"
if ! grep -q "Invalid current date." <<<"$output"; then
    echo "Test 4c failed: non-leap date should be rejected" >&2
    exit 1
fi
output="$(printf '%s\n1\n2024-02-29\n1003\nCarol\n2000-01-01\n24\nGulu\nCM00003\n0700123456\n-500\n9\n' "$PASS1" | "$ABS_BIN")"
if ! grep -q "Invalid deposit amount." <<<"$output"; then
    echo "Test 4c failed: negative initial deposit should be rejected" >&2
    exit 1
fi
output="$(printf '%s\n2\n1001\n99\n0\n6\n1\n' "$PASS1" | "$ABS_BIN")"
if ! grep -q "Record was not modified." <<<"$output" || ! grep -q "Alice Nakato" <<<"$output"; then
    echo "Test 4c failed: invalid edit choice dropped record" >&2
    exit 1
fi
output="$(printf '%s\n3\n1001\n1\n-1000\n0\n3\n1001\n2\n999999\n0\n3\n1001\n99\n1\n' "$PASS1" | "$ABS_BIN")"
if ! grep -q "Invalid deposit amount." <<<"$output" ||
   ! grep -q "Insufficient balance." <<<"$output" ||
   ! grep -q "Invalid choice. No transaction made." <<<"$output"; then
    echo "Test 4c failed: transaction validation failed" >&2
    exit 1
fi
output="$(printf '%s\n5\n1002\nn\n0\n6\n1\n' "$PASS1" | "$ABS_BIN")"
if ! grep -q "Deletion cancelled." <<<"$output" || ! grep -q "Bob" <<<"$output"; then
    echo "Test 4c failed: cancelled delete removed record" >&2
    exit 1
fi
output="$(printf '%s\n5\n1002\ny\n0\n6\n1\n' "$PASS1" | "$ABS_BIN")"
if ! grep -q "Record deleted successfully." <<<"$output" || grep -q "Bob" <<<"$output"; then
    echo "Test 4c failed: confirmed delete did not remove record" >&2
    exit 1
fi

# Test 4d: leading-zero phone, +256 country code, exact trillion-range integer math, wide citizenship
output="$(printf '%s\n6\n1\n' "$PASS1" | "$ABS_BIN")"
if ! grep -q "0772123456" <<<"$output"; then
    echo "Test 4d failed: leading zero lost from phone number" >&2
    exit 1
fi
output="$(printf '%s\n2\n1001\n2\n+256772123456\n0\n4\n1\n1001\n1\n' "$PASS1" | "$ABS_BIN")"
if ! grep -q "+256772123456" <<<"$output"; then
    echo "Test 4d failed: country-code phone number not preserved" >&2
    exit 1
fi
output="$(printf '%s\n1\n2025-01-15\n1004\nDavid\n1990-01-01\n35\nJinja\nCM950012345678-UG\n0751123456\n999999999999\n1\n0\n3\n1004\n1\n1\n0\n4\n1\n1004\n1\n' "$PASS1" | "$ABS_BIN")"
if ! grep -q "1000000000000" <<<"$output" || ! grep -q "CM950012345678-UG" <<<"$output"; then
    echo "Test 4d failed: exact large integer balance or wide citizenship id lost" >&2
    exit 1
fi
output="$(printf '%s\n3\n1004\n1\n1\n0\n3\n1001\n1\n100.5\n1\n' "$PASS1" | "$ABS_BIN")"
if ! grep -q "exceeds allowed balance" <<<"$output" || ! grep -q "Invalid deposit amount." <<<"$output"; then
    echo "Test 4d failed: overflow or fractional amount not rejected" >&2
    exit 1
fi

# Test 4e: cancel navigation with 0 returns straight to main menu
output="$(printf '%s\n2\n0\n3\n0\n4\n0\n5\n0\n9\n' "$PASS1" | "$ABS_BIN")"
if ! grep -q "Thank you for using Karugutu Sacco." <<<"$output"; then
    echo "Test 4e failed: cancel navigation with 0 failed" >&2
    exit 1
fi

# Test 5: change password (option 8)
output="$(printf '%s\n8\n%s\n%s\n%s\n9\n' "$PASS1" "$PASS1" "$PASS2" "$PASS2" | "$ABS_BIN")"
if ! grep -q "Password saved securely." <<<"$output"; then
    echo "Test 5 failed: password change did not save" >&2
    exit 1
fi
set +e
printf '%s\n%s\n%s\n' "$PASS1" "$PASS1" "$PASS1" | "$ABS_BIN" > /dev/null
old_status=$?
set -e
if [[ $old_status -eq 0 ]]; then
    echo "Test 5 failed: old password still accepted" >&2
    exit 1
fi
output="$(printf '%s\n9\n' "$PASS2" | "$ABS_BIN")"
if ! grep -q "Main menu:" <<<"$output"; then
    echo "Test 5 failed: new password did not log in" >&2
    exit 1
fi

# Test 6: oversized password rejected cleanly
long_pass="$(printf 'A%.0s' {1..200})"
set +e
output="$(printf '%s\n%s\n%s\n' "$long_pass" "$long_pass" "$long_pass" | "$ABS_BIN")"
status=$?
set -e
if [[ $status -eq 0 ]] || ! grep -q "Wrong password" <<<"$output"; then
    echo "Test 6 failed: oversized password should be rejected cleanly" >&2
    exit 1
fi

# Test 7: oversized name aborts cleanly
long_name="$(printf 'B%.0s' {1..200})"
printf '%s\n1\n2025-01-15\n2002\n%s\n' "$PASS2" "$long_name" | "$ABS_BIN" > /dev/null

# Test 8: tampered record line and invalid header are rejected safely
printf 'sacco_db_v2\n9999\tTampered\t1990-01-01\t35\tNowhere\tCM000\t0700000000\tSaving\t1000\t2025-01-01\t2025-01-01\tactive\tdeadbeef\n' > record.dat
output="$(printf '%s\n6\n1\n' "$PASS2" | "$ABS_BIN")"
if ! grep -q "corrupted record line" <<<"$output" || ! grep -q "No records found." <<<"$output"; then
    echo "Test 8 failed: tampered crc line should be rejected safely" >&2
    exit 1
fi
printf 'corrupt garbage header\n' > record.dat
output="$(printf '%s\n6\n1\n' "$PASS2" | "$ABS_BIN")"
if ! grep -q "header is invalid" <<<"$output"; then
    echo "Test 8 failed: invalid header should be rejected safely" >&2
    exit 1
fi

# Test 9: owner-only permissions and audit log contents
for f in password.dat sacco.lock audit.log transactions.tsv accounts_export.csv; do
    if [[ "$(file_mode "$f")" != "600" ]]; then
        echo "Test 9 failed: expected $f mode 600" >&2
        exit 1
    fi
done
for action in password_setup login_ok login_fail login_lockout account_create transfer interest_post account_edit_name account_close export_csv fixed_tx_blocked withdraw_denied account_delete_cancel account_delete password_change_ok; do
    if ! grep -q "action=$action " audit.log; then
        echo "Test 9 failed: missing audit action $action" >&2
        cat audit.log >&2
        exit 1
    fi
done
if grep -q "$PASS1" audit.log || grep -q "$PASS2" audit.log || grep -q "CM95001" audit.log; then
    echo "Test 9 failed: sensitive secret found in audit.log" >&2
    exit 1
fi

# Test 10: repeated invalid menu choices handled iteratively without hang or crash
bad_stream="$PASS2"$'\n'
for _ in {1..50}; do
    bad_stream+=$'abc\n99\n-5\n'
done
bad_stream+=$'9\n'
output="$(printf '%s' "$bad_stream" | "$ABS_BIN")"
if ! grep -q "Invalid choice. Please enter a number from 1 to 9." <<<"$output" ||
   ! grep -q "Thank you for using Karugutu Sacco." <<<"$output"; then
    echo "Test 10 failed: repeated invalid menu loop did not exit cleanly" >&2
    exit 1
fi

echo "All smoke tests passed for $BIN"
