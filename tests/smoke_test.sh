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

PASS1="strong-pass-123"
PASS2="rotated-pass-456"

# Test 1: first-run setup rejects short password and mismatch, then saves salted hash
output="$(printf 'short\n%s\nwrong-confirm\n%s\n%s\n8\n' "$PASS1" "$PASS1" "$PASS1" | "$ABS_BIN")"
if ! grep -q "minimum 8 characters" <<<"$output"; then
    echo "Test 1 failed: missing minimum length prompt" >&2
    exit 1
fi
if ! grep -q "Password saved securely." <<<"$output"; then
    echo "Test 1 failed: setup did not save password" >&2
    echo "$output" >&2
    exit 1
fi
if [[ ! -f password.dat ]]; then
    echo "Test 1 failed: password.dat not created" >&2
    exit 1
fi
if grep -q "$PASS1" password.dat; then
    echo "Test 1 failed: plaintext password found in password.dat" >&2
    exit 1
fi
if ! grep -q '^v1:100000:[0-9a-f]\{32\}:[0-9a-f]\{64\}$' password.dat; then
    echo "Test 1 failed: unexpected password.dat format" >&2
    cat password.dat >&2
    exit 1
fi
if [[ "$(uname -s)" == "Darwin" ]]; then
    perms="$(stat -f '%Lp' password.dat)"
else
    perms="$(stat -c '%a' password.dat)"
fi
if [[ "$perms" != "600" ]]; then
    echo "Test 1 failed: expected password.dat mode 600, got $perms" >&2
    exit 1
fi

# Test 2: valid login and clean exit via menu option 8
output="$(printf '%s\n8\n' "$PASS1" | "$ABS_BIN")"
if ! grep -q "Main Menu" <<<"$output"; then
    echo "Test 2 failed: expected main menu output" >&2
    echo "$output" >&2
    exit 1
fi
if ! grep -q "Thank you for using Karugutu Sacco." <<<"$output"; then
    echo "Test 2 failed: expected clean exit message" >&2
    echo "$output" >&2
    exit 1
fi

# Test 3: 3 wrong passwords trigger lockout and non-zero exit
set +e
output="$(printf 'bad1\nbad2\nbad3\n' | "$ABS_BIN")"
status=$?
set -e
if [[ $status -eq 0 ]]; then
    echo "Test 3 failed: expected non-zero exit on lockout" >&2
    exit 1
fi
if ! grep -q "Too many failed attempts." <<<"$output"; then
    echo "Test 3 failed: expected lockout message" >&2
    echo "$output" >&2
    exit 1
fi

# Test 3b: operations before record.dat exists must not crash
for opt in 2 3 4 5; do
    output="$(printf '%s\n%s\n8\n' "$PASS1" "$opt" | "$ABS_BIN")"
    if ! grep -q "No records found yet." <<<"$output"; then
        echo "Test 3b failed: missing friendly message for option $opt" >&2
        echo "$output" >&2
        exit 1
    fi
done
output="$(printf '%s\n6\n0\n' "$PASS1" | "$ABS_BIN")"
if ! grep -q "No Records" <<<"$output"; then
    echo "Test 3b failed: missing friendly message for empty client list" >&2
    exit 1
fi

# Test 4: create a new account with multi-word name and address and view it in the client list
output="$(printf '%s\n1\n01/15/2025\n1001\nAlice Nakato\n05/20/1995\n29\nPlot 12 Kampala Road\nCM95001\n0772123456\n50000\n1\n1\n6\n0\n' "$PASS1" | "$ABS_BIN")"
if ! grep -q "Account Created Successfully" <<<"$output"; then
    echo "Test 4 failed: account creation message missing" >&2
    echo "$output" >&2
    exit 1
fi
if ! grep -q "Alice Nakato" <<<"$output" || ! grep -q "Plot 12 Kampala Road" <<<"$output"; then
    echo "Test 4 failed: multi-word name or address lost" >&2
    echo "$output" >&2
    exit 1
fi
if [[ "$(head -n 1 record.dat)" != "sacco_db_v1" ]]; then
    echo "Test 4 failed: missing sacco_db_v1 header" >&2
    head -n 2 record.dat >&2
    exit 1
fi
if [[ "$(uname -s)" == "Darwin" ]]; then
    rec_perms="$(stat -f '%Lp' record.dat)"
else
    rec_perms="$(stat -c '%a' record.dat)"
fi
if [[ "$rec_perms" != "600" ]]; then
    echo "Test 4 failed: expected record.dat mode 600, got $rec_perms" >&2
    exit 1
fi

# Test 4b: deposit date must not be overwritten by duplicate scan, and fixed account blocks tx
printf '%s\n1\n03/15/2025\n1002\nBob\n02/10/1990\n35\nMbarara\nCM90002\n0782123456\n100000\n3\n1\n8\n' "$PASS1" | "$ABS_BIN" > /dev/null
output="$(printf '%s\n4\n1\n1002\n0\n' "$PASS1" | "$ABS_BIN")"
if ! grep -q "Date Of Deposit: 3/15/2025" <<<"$output"; then
    echo "Test 4b failed: deposit date overwritten during duplicate check" >&2
    echo "$output" >&2
    exit 1
fi
output="$(printf '%s\n3\n1002\n6\n0\n' "$PASS1" | "$ABS_BIN")"
if ! grep -q "Fixed Accounts" <<<"$output"; then
    echo "Test 4b failed: fixed account block message missing" >&2
    exit 1
fi
if ! grep -q "Alice Nakato" <<<"$output" || ! grep -q "Bob" <<<"$output"; then
    echo "Test 4b failed: records lost after blocked fixed-account transaction" >&2
    echo "$output" >&2
    exit 1
fi
if compgen -G "*.tmp.*" > /dev/null || [[ -e new.dat ]]; then
    echo "Test 4b failed: leftover temporary file found" >&2
    ls -la >&2
    exit 1
fi

# Test 4b2: searching by shared name shows all matching accounts
printf '%s\n1\n04/01/2025\n1005\nAlice Nakato\n06/10/1992\n32\nEntebbe\nCM92005\n0701111222\n25000\n2\n1\n8\n' "$PASS1" | "$ABS_BIN" > /dev/null
output="$(printf '%s\n4\n2\nAlice Nakato\n0\n' "$PASS1" | "$ABS_BIN")"
if ! grep -q "Account No.: 1001" <<<"$output" || ! grep -q "Account No.: 1005" <<<"$output"; then
    echo "Test 4b2 failed: name search did not show all matching accounts" >&2
    echo "$output" >&2
    exit 1
fi
printf '%s\n5\n1005\ny\n1\n8\n' "$PASS1" | "$ABS_BIN" > /dev/null

# Test 4c: validation rejects bad dates, bad amounts, overdrafts, invalid edit/transact choices, and respects delete cancel
output="$(printf '%s\n1\n02/29/2025\n8\n' "$PASS1" | "$ABS_BIN")"
if ! grep -q "Invalid current date." <<<"$output"; then
    echo "Test 4c failed: non-leap date should be rejected" >&2
    exit 1
fi
output="$(printf '%s\n1\n02/29/2024\n1003\nCarol\n01/01/2000\n24\nGulu\nCM00003\n0700123456\n-500\n8\n' "$PASS1" | "$ABS_BIN")"
if ! grep -q "Invalid deposit amount." <<<"$output"; then
    echo "Test 4c failed: negative initial deposit should be rejected" >&2
    exit 1
fi
output="$(printf '%s\n2\n1001\n99\n1\n6\n0\n' "$PASS1" | "$ABS_BIN")"
if ! grep -q "Record was not modified." <<<"$output" || ! grep -q "Alice" <<<"$output"; then
    echo "Test 4c failed: invalid edit choice dropped record" >&2
    echo "$output" >&2
    exit 1
fi
output="$(printf '%s\n3\n1001\n1\n-1000\n1\n8\n' "$PASS1" | "$ABS_BIN")"
if ! grep -q "Invalid deposit amount." <<<"$output"; then
    echo "Test 4c failed: negative deposit should be rejected" >&2
    exit 1
fi
output="$(printf '%s\n3\n1001\n2\n999999\n1\n8\n' "$PASS1" | "$ABS_BIN")"
if ! grep -q "Insufficient balance." <<<"$output"; then
    echo "Test 4c failed: overdraft should be rejected" >&2
    exit 1
fi
output="$(printf '%s\n3\n1001\n99\n1\n8\n' "$PASS1" | "$ABS_BIN")"
if ! grep -q "Invalid choice. No transaction made." <<<"$output"; then
    echo "Test 4c failed: invalid transaction choice should be rejected" >&2
    exit 1
fi
output="$(printf '%s\n4\n1\n1001\n0\n' "$PASS1" | "$ABS_BIN")"
if ! grep -q "50000" <<<"$output"; then
    echo "Test 4c failed: balance changed after rejected transactions" >&2
    echo "$output" >&2
    exit 1
fi
output="$(printf '%s\n5\n1002\nn\n1\n6\n0\n' "$PASS1" | "$ABS_BIN")"
if ! grep -q "Deletion cancelled." <<<"$output" || ! grep -q "Bob" <<<"$output"; then
    echo "Test 4c failed: cancelled delete removed record" >&2
    echo "$output" >&2
    exit 1
fi
output="$(printf '%s\n5\n1002\ny\n1\n6\n0\n' "$PASS1" | "$ABS_BIN")"
if ! grep -q "Record Deleted Successfully" <<<"$output" || grep -q "Bob" <<<"$output"; then
    echo "Test 4c failed: confirmed delete did not remove record" >&2
    echo "$output" >&2
    exit 1
fi

# Test 4d: integer Ugx precision, leading-zero and + country-code phones, wider citizenship id
output="$(printf '%s\n6\n0\n' "$PASS1" | "$ABS_BIN")"
if ! grep -q "0772123456" <<<"$output"; then
    echo "Test 4d failed: leading zero lost from phone number" >&2
    echo "$output" >&2
    exit 1
fi
output="$(printf '%s\n2\n1001\n2\n+256772123456\n1\n4\n1\n1001\n0\n' "$PASS1" | "$ABS_BIN")"
if ! grep -q "+256772123456" <<<"$output"; then
    echo "Test 4d failed: country-code phone number not preserved" >&2
    echo "$output" >&2
    exit 1
fi
output="$(printf '%s\n1\n01/15/2025\n1004\nDavid\n01/01/1990\n35\nJinja\nCM950012345678-UG\n0751123456\n999999999999\n1\n1\n3\n1004\n1\n1\n1\n4\n1\n1004\n0\n' "$PASS1" | "$ABS_BIN")"
if ! grep -q "1000000000000" <<<"$output" || ! grep -q "CM950012345678-UG" <<<"$output"; then
    echo "Test 4d failed: exact large integer balance or wide citizenship id lost" >&2
    echo "$output" >&2
    exit 1
fi
output="$(printf '%s\n3\n1004\n1\n1\n1\n8\n' "$PASS1" | "$ABS_BIN")"
if ! grep -q "exceeds allowed balance" <<<"$output"; then
    echo "Test 4d failed: overflow above max balance not rejected" >&2
    exit 1
fi
output="$(printf '%s\n3\n1001\n1\n100.5\n1\n8\n' "$PASS1" | "$ABS_BIN")"
if ! grep -q "Invalid deposit amount." <<<"$output"; then
    echo "Test 4d failed: fractional amount should be rejected" >&2
    exit 1
fi

# Test 5: change password, confirm old fails and new succeeds
output="$(printf '%s\n7\n%s\n%s\n%s\n8\n' "$PASS1" "$PASS1" "$PASS2" "$PASS2" | "$ABS_BIN")"
if ! grep -q "Password saved securely." <<<"$output"; then
    echo "Test 5 failed: password change did not save" >&2
    echo "$output" >&2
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
output="$(printf '%s\n8\n' "$PASS2" | "$ABS_BIN")"
if ! grep -q "Main Menu" <<<"$output"; then
    echo "Test 5 failed: new password did not log in" >&2
    exit 1
fi

# Test 6: oversized password must not overflow buffer
long_pass="$(printf 'A%.0s' {1..200})"
set +e
output="$(printf '%s\n%s\n%s\n' "$long_pass" "$long_pass" "$long_pass" | "$ABS_BIN")"
status=$?
set -e
if [[ $status -eq 0 ]] || ! grep -q "Wrong password" <<<"$output"; then
    echo "Test 6 failed: oversized password should be rejected cleanly" >&2
    exit 1
fi

# Test 7: oversized name in new account must abort cleanly without overflow
long_name="$(printf 'B%.0s' {1..200})"
printf '%s\n1\n01/15/2025\n2002\n%s\n' "$PASS2" "$long_name" | "$ABS_BIN" > /dev/null

# Test 8: tampered record line and invalid header are rejected safely
printf 'sacco_db_v1\n9999\tTampered\t1/1/1990\t35\tNowhere\tCM000\t0700000000\tSaving\t1000\t1/1/2025\t1/1/2025\tdeadbeef\n' > record.dat
output="$(printf '%s\n6\n0\n' "$PASS2" | "$ABS_BIN")"
if ! grep -q "corrupted record line" <<<"$output" || ! grep -q "No Records" <<<"$output"; then
    echo "Test 8 failed: tampered crc line should be rejected safely" >&2
    echo "$output" >&2
    exit 1
fi
printf 'corrupt garbage header\n' > record.dat
output="$(printf '%s\n6\n0\n' "$PASS2" | "$ABS_BIN")"
if ! grep -q "header is invalid" <<<"$output"; then
    echo "Test 8 failed: invalid header should be rejected safely" >&2
    echo "$output" >&2
    exit 1
fi

# Test 9: owner-only permissions and audit log contents
for f in password.dat sacco.lock audit.log; do
    if [[ "$(uname -s)" == "Darwin" ]]; then
        m="$(stat -f '%Lp' "$f")"
    else
        m="$(stat -c '%a' "$f")"
    fi
    if [[ "$m" != "600" ]]; then
        echo "Test 9 failed: expected $f mode 600, got $m" >&2
        exit 1
    fi
done
for action in password_setup login_ok login_fail login_lockout account_create fixed_tx_blocked withdraw_denied account_delete_cancel account_delete password_change_ok; do
    if ! grep -q "action=$action " audit.log; then
        echo "Test 9 failed: missing audit action $action" >&2
        cat audit.log >&2
        exit 1
    fi
done
if grep -q "$PASS1" audit.log || grep -q "$PASS2" audit.log || grep -q "CM95001" audit.log; then
    echo "Test 9 failed: sensitive secret found in audit.log" >&2
    cat audit.log >&2
    exit 1
fi

# Test 10: repeated invalid menu choices handled iteratively without hang or crash
bad_stream="$PASS2"$'\n'
for _ in {1..50}; do
    bad_stream+=$'abc\n99\n-5\n'
done
bad_stream+=$'8\n'
output="$(printf '%s' "$bad_stream" | "$ABS_BIN")"
if ! grep -q "Invalid choice. Please enter a number from 1 to 8." <<<"$output"; then
    echo "Test 10 failed: missing invalid menu choice feedback" >&2
    exit 1
fi
if ! grep -q "Thank you for using Karugutu Sacco." <<<"$output"; then
    echo "Test 10 failed: did not exit cleanly after invalid menu loop" >&2
    exit 1
fi

echo "All smoke tests passed for $BIN"
