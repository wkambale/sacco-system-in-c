#if defined(__APPLE__)
#define _DARWIN_C_SOURCE
#elif !defined(_WIN32)
#define _POSIX_C_SOURCE 200809L
#endif

#include "../src/account.h"
#include "../src/interest.h"
#include "../src/ledger.h"
#include "../src/storage.h"
#include "../src/validation.h"

#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if defined(_WIN32)
#include <direct.h>
#else
#include <sys/stat.h>
#include <unistd.h>
#endif

static int check(int cond, const char *msg)
{
    if (!cond)
    {
        fprintf(stderr, "Fail: %s\n", msg);
        return 1;
    }
    return 0;
}

int main(void)
{
    int failures = 0;
    int64_t out = 0;
    AccountList list;
    AccountList loaded;
    Account acc;
    size_t corrupt = 0;
    char dir_tmpl[] = "/tmp/sacco_core_XXXXXX";
    char *tmpdir = NULL;

    /* Compact struct sanity checks */
    failures += check(sizeof(Date) == 4, "Date should be compact 4 bytes");
    failures += check(sizeof(Account) <= 216, "Account struct should stay compact");

    /* Validation checks */
    failures += check(is_leap_year(2024) && !is_leap_year(2025) && !is_leap_year(1900) && is_leap_year(2000),
                      "leap year logic");
    failures += check(is_valid_date((Date){2024, 2, 29}), "valid leap date");
    failures += check(!is_valid_date((Date){2025, 2, 29}), "invalid non-leap date");
    {
        Date iso = {0, 0, 0};
        Date legacy = {0, 0, 0};
        failures += check(parse_date_str("2025-03-15", &iso) == 0 &&
                          iso.year == 2025 && iso.month == 3 && iso.day == 15, "parse yyyy-mm-dd");
        failures += check(parse_date_str("03/15/2025", &legacy) == 0 &&
                          legacy.year == 2025 && legacy.month == 3 && legacy.day == 15, "parse legacy mm/dd/yyyy");
        failures += check(parse_date_str("2025-02-29", &iso) != 0, "reject invalid iso leap date");
    }
    failures += check(is_valid_age(30, (Date){1995, 5, 1}, (Date){2025, 6, 1}), "valid age");
    failures += check(!is_valid_age(10, (Date){1995, 5, 1}, (Date){2025, 6, 1}), "invalid age mismatch");
    failures += check(is_valid_phone("0772123456"), "local phone with leading zero");
    failures += check(is_valid_phone("+256772123456"), "international phone");
    failures += check(!is_valid_phone("123"), "too short phone rejected");
    failures += check(!is_valid_phone("0772abc456"), "alpha phone rejected");
    failures += check(is_valid_citizenship("CM950012345678-UG"), "wide citizenship id");
    failures += check(!is_valid_citizenship("ab"), "short citizenship rejected");
    failures += check(safe_add_i64(999999999999LL, 1, &out) == 0 && out == 1000000000000LL, "safe_add exact");
    failures += check(safe_add_i64(INT64_MAX, 1, &out) != 0, "safe_add overflow detected");
    failures += check(safe_sub_i64(INT64_MIN, 1, &out) != 0, "safe_sub underflow detected");

    /* Interest and maturity date checks */
    failures += check(interest_ugx(1000000LL, 12, 12) == 120000LL, "12% annual interest");
    failures += check(interest_ugx(1000000LL, 8, 1) == 6667LL, "8% monthly rounded interest");
    {
        Date m = add_years_safe((Date){2024, 2, 29}, 1);
        failures += check(m.year == 2025 && m.month == 2 && m.day == 28, "leap maturity clamped to Feb 28");
    }

    /* AccountList dynamic growth, lookup, and next id */
    account_list_init(&list);
    failures += check(account_list_next_id(&list) == 1001u, "first auto id is 1001");
    for (uint32_t i = 1; i <= 40; i++)
    {
        memset(&acc, 0, sizeof(acc));
        acc.acc_no = i;
        acc.balance = (int64_t)i * 1000;
        acc.dob = (Date){1990, 1, 1};
        acc.deposit_date = (Date){2025, 3, 15};
        acc.last_tx_date = (Date){2025, 3, 15};
        acc.age = 35;
        acc.type = (uint8_t)ACC_SAVING;
        acc.status = (uint8_t)((i == 40) ? ACC_STATUS_CLOSED : ACC_STATUS_ACTIVE);
        snprintf(acc.name, sizeof(acc.name), "Member %u", i);
        snprintf(acc.address, sizeof(acc.address), "Plot %u Kampala Road", i);
        snprintf(acc.citizenship, sizeof(acc.citizenship), "CM90%05u", i);
        snprintf(acc.phone, sizeof(acc.phone), "+25677200%04u", i);
        failures += check(account_list_push(&list, &acc) == 0, "account_list_push");
    }
    failures += check(list.count == 40, "account_list count");
    failures += check(account_list_find(&list, 25) != NULL &&
                      account_list_find(&list, 25)->balance == 25000, "account_list_find");
    failures += check(account_list_next_id(&list) == 1001u, "auto id starts at least at 1001");

    /* Storage v2 round-trip, comma-separated export, ledger round-trip, and v1 compatibility */
#if !defined(_WIN32)
    tmpdir = mkdtemp(dir_tmpl);
    if (tmpdir != NULL)
    {
        char rec_path[512];
        char csv_path[512];
        char led_path[512];
        char buf[256];
        FILE *fp;
        LedgerEntry entry;
        LedgerList ledger;

        failures += check(storage_save_accounts(tmpdir, &list) == 0, "storage_save_accounts v2");
        failures += check(storage_load_accounts(tmpdir, &loaded, &corrupt) == 0, "storage_load_accounts v2");
        failures += check(corrupt == 0 && loaded.count == 40, "round-trip count");
        failures += check(strcmp(loaded.items[0].name, "Member 1") == 0, "multi-word name round-trip");
        failures += check(loaded.items[39].status == ACC_STATUS_CLOSED, "closed status round-trip");
        account_list_free(&loaded);

        /* Comma-separated export with formula-injection protection */
        failures += check(storage_export_csv(tmpdir, &list, csv_path, sizeof(csv_path)) == 0, "export csv");
        fp = fopen(csv_path, "r");
        failures += check(fp != NULL, "open exported csv");
        if (fp != NULL)
        {
            int saw_escaped_phone = 0;
            while (fgets(buf, (int)sizeof(buf), fp) != NULL)
            {
                if (strstr(buf, "\"'+256772000001\"") != NULL)
                    saw_escaped_phone = 1;
            }
            (void)fclose(fp);
            failures += check(saw_escaped_phone, "csv formula prefix escaped");
        }

        /* Ledger append and load */
        memset(&entry, 0, sizeof(entry));
        entry.acc_no = 1;
        entry.date = (Date){2025, 3, 15};
        entry.amount = 1000;
        entry.balance_after = 1000;
        strcpy(entry.type, "opening");
        strcpy(entry.note, "initial_deposit");
        failures += check(ledger_append(tmpdir, &entry) == 0, "ledger_append");
        failures += check(ledger_load_for_account(tmpdir, 1, &ledger) == 0 && ledger.count == 1,
                          "ledger_load_for_account");
        ledger_list_free(&ledger);

        if (storage_join_path(rec_path, sizeof(rec_path), tmpdir, RECORD_FILE_NAME) == 0)
            (void)unlink(rec_path);
        if (storage_join_path(led_path, sizeof(led_path), tmpdir, LEDGER_FILE_NAME) == 0)
            (void)unlink(led_path);
        (void)unlink(csv_path);
        (void)rmdir(tmpdir);
    }
    else
    {
        failures += check(0, "mkdtemp failed");
    }
#endif

    account_list_free(&list);

    if (failures == 0)
    {
        printf("All core unit tests passed\n");
        return 0;
    }
    return 1;
}
