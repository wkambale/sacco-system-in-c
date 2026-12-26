# Karugutu Sacco account management system

A command-line savings and credit cooperative society (Sacco) account management system written in portable C11 with zero external runtime dependencies.

## Features

- Account management: create accounts with manual or automatic sequential numbers, update member names, addresses, or phone numbers, close zero-balance accounts, delete accounts with confirmation, search by account number or shared name, and browse an aligned paginated client list with totals.
- Transactions and ledger: deposit, withdraw with overdraft protection, transfer atomically between active non-fixed accounts, post monthly saving interest, and inspect per-account transaction statements stored in an append-only ledger.
- Exact financial math: balances and interest use 64-bit integer Ugandan shillings (Ugx) with overflow-checked addition, subtraction, and rounding.
- Reporting: view a summary dashboard with account counts and total deposits, and export formula-safe comma-separated reports.
- Security and integrity: salted pbkdf2-hmac-sha-256 password hashing, hidden terminal password input, retry lockout, owner-only file permissions, advisory file locking, atomic temporary-file writes, crc-32 record checks, memory wiping, and structured audit logging.

## Prerequisites

- A C11 compiler (such as Clang or Gcc)
- `make`
- Python 3 (for the automated typography check)
- A Posix shell (for the integration smoke tests)

On Windows, the source includes platform guards for console echo handling, file locking, and atomic replacement, though continuous integration builds and tests on Linux.

## Building

Clone the repository and build with strict warning flags:

```sh
git clone https://github.com/wkambale/sacco-system-in-c.git
cd sacco-system-in-c
make
```

Available `make` targets:

- `make`: builds the release binary at `build/sacco`.
- `make debug`: builds `build/sacco_debug` with address and undefined behavior sanitizers enabled.
- `make typography`: checks source files, tests, docs, and workflows against repository typography rules.
- `make test`: runs typography checks, crypto unit tests, core unit tests, and integration smoke tests on the release binary.
- `make test-debug`: runs the full unit and smoke test suite on the sanitized debug binary.
- `make clean`: removes the `build/` directory.

## First-run setup and usage

Run the compiled program:

```sh
./build/sacco
```

On the first run (when `password.dat` does not exist in the data directory), the program prompts you to create and confirm a system password of at least 8 characters. Input echo is disabled on interactive terminals.

After signing in (maximum 3 failed attempts per run), the main menu offers:

1. Open new account: enter `0` for an automatic sequential account number, provide dates in `yyyy-mm-dd` format (for example `2025-01-15`), choose an account type (`1` Saving, `2` Current, `3` Fixed1, `4` Fixed2, `5` Fixed3), and record the initial deposit.
2. Update existing account: change address, phone number (preserving leading zeros and optional `+` prefixes), or member name, or close an account whose balance is zero.
3. Make transaction: deposit, withdraw, transfer between active non-fixed accounts, or post monthly interest to a saving account.
4. View account details: look up by account number or name; all matching accounts are displayed with interest estimates and leap-day-safe maturity dates.
5. Delete account: remove an account after explicit confirmation.
6. View client list: inspect accounts in a fixed-width aligned table with totals and 20-row pagination.
7. Reports and export: view the summary dashboard, inspect a transaction statement, or export `accounts_export.csv`.
8. Change password: verify the current password and store a new salted hash.
9. Exit: quit cleanly after wiping sensitive buffers.

Throughout submenus, entering `0` cancels or returns to the main menu consistently.

## Command-line options

- `-h`, `--help`: print usage information and exit.
- `-v`, `--version`: print version information and exit.
- `--data-dir <dir>`: store all runtime data files inside `<dir>` (created with mode `0700` on Posix if missing).

## Data file layout

All files below are created inside the active data directory with owner-only permissions (`0600` on Posix):

- `password.dat`: salted pbkdf2-hmac-sha-256 hash (`v1:<iterations>:<salt_hex>:<hash_hex>`).
- `record.dat`: versioned tab-separated account store (`sacco_db_v2` header; `sacco_db_v1` files remain readable) with per-line crc-32 checksums.
- `transactions.tsv`: append-only transaction ledger (`sacco_ledger_v1` header) with per-line crc-32 checksums.
- `audit.log`: append-only audit log with Utc timestamps, action names, account numbers, and outcomes (no passwords, citizenship identifiers, addresses, or phone numbers).
- `sacco.lock`: advisory lock file coordinating concurrent updates.
- `accounts_export.csv`: generated report with quoted cells and spreadsheet formula-injection neutralization on leading `=`, `+`, `-`, and `@` characters.

Do not edit `record.dat` or `transactions.tsv` manually; lines failing crc-32 verification are skipped as corrupted.

## Security design notes and limitations

- Password storage uses 100,000 iterations of pbkdf2-hmac-sha-256 with a 16-byte random salt from the operating system and constant-time comparison.
- All file updates write to a unique temporary file in the same directory, flush and sync to disk, and replace the target atomically under an exclusive advisory lock.
- Data files (`record.dat`, `transactions.tsv`, `audit.log`, and `accounts_export.csv`) are protected with `0600` owner-only permissions rather than application-level encryption. This keeps backups, inspection, and recovery straightforward without adding key-management failure modes where a forgotten password permanently destroys member records. For deployments requiring confidentiality at rest against offline disk access, enable operating-system full-disk encryption (such as FileVault, Luks, or BitLocker).
- This program is designed as a single-operator local tool rather than a multi-user networked service.

## Project layout

- `src/account.h`, `src/account.c`: compact `Account` and `Date` types, account statuses, and dynamic `AccountList`.
- `src/validation.h`, `src/validation.c`: date, age, phone, citizenship, amount, and overflow-checked integer arithmetic helpers.
- `src/interest.h`, `src/interest.c`: integer Ugx interest rates, calculations, and leap-day-safe maturity dates.
- `src/auth_crypto.h`, `src/auth_crypto.c`: zero-dependency sha-256, hmac-sha-256, pbkdf2-hmac-sha-256, operating-system randomness, constant-time compare, and memory wiping.
- `src/auth.h`, `src/auth.c`: password setup, hidden terminal input, verification, and failure delay.
- `src/audit.h`, `src/audit.c`: structured append-only audit logger.
- `src/storage.h`, `src/storage.c`: advisory locking, atomic temporary-file writes, versioned record persistence, crc-32 checks, and comma-separated export.
- `src/ledger.h`, `src/ledger.c`: append-only per-account transaction ledger.
- `src/ui.h`, `src/ui.c`: bounded line input, iterative menu loop, aligned tables, and user prompts.
- `src/main.c`: command-line option parsing, data directory setup, `umask`, and login flow.
- `tests/test_crypto.c`: unit tests against official sha-256, hmac-sha-256, and pbkdf2-hmac-sha-256 vectors.
- `tests/test_core.c`: unit tests for structs, validation, interest math, storage round-trips, export escaping, and ledger persistence.
- `tests/smoke_test.sh`: end-to-end integration tests covering options, authentication, permissions, validation, transfers, closing, corruption handling, and audit logging.
- `tests/check_typography.py`: automated typography enforcement script.

## Testing

Run the full release and sanitized debug suites before opening a pull request:

```sh
make test
make test-debug
```

Continuous integration runs both targets on pushes to `master` and on every pull request.

## Contributing

1. Fork the repository and create a branch for a single focused issue.
2. Make your changes with matching unit or smoke test coverage.
3. Follow the repository typography rules (enforced by `make typography`):
   - Write `and` instead of ampersands in prose.
   - Avoid em and en dashes.
   - Do not use emojis or non-ascii characters.
   - Use sentence case rather than all-caps words or title case in prose, headings, prompts, and comments.
4. Ensure `make test` and `make test-debug` pass before opening a pull request.

## License

This project is licensed under the Mit license. See the [license file](LICENSE) for details.
