#if !defined(_WIN32)
#define _POSIX_C_SOURCE 200809L
#endif

#include "ui.h"

#include "account.h"
#include "audit.h"
#include "auth.h"
#include "auth_crypto.h"
#include "interest.h"
#include "ledger.h"
#include "storage.h"
#include "validation.h"

#include <ctype.h>
#include <errno.h>
#include <inttypes.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if defined(_WIN32)
#include <io.h>
#else
#include <unistd.h>
#endif

void ui_clear_screen(void)
{
#if defined(_WIN32)
    int is_tty = _isatty(_fileno(stdout));
#else
    int is_tty = isatty(fileno(stdout));
#endif
    if (is_tty)
    {
        fputs("\033[H\033[J", stdout);
        fflush(stdout);
    }
}

static void discard_line(void)
{
    int ch;
    while ((ch = getchar()) != '\n' && ch != EOF)
    {
    }
}

int ui_read_line(char *buf, size_t size)
{
    size_t len;
    if (size == 0)
        return -2;
    if (fgets(buf, (int)size, stdin) == NULL)
        return -1;
    len = strlen(buf);
    if (len > 0 && buf[len - 1] == '\n')
    {
        buf[--len] = '\0';
    }
    else if (!feof(stdin))
    {
        discard_line();
        buf[0] = '\0';
        return -2;
    }
    while (len > 0 && buf[len - 1] == '\r')
        buf[--len] = '\0';
    return 0;
}

static int read_token(char *buf, size_t size)
{
    char *start;
    char *end;
    int rc = ui_read_line(buf, size);
    if (rc != 0)
        return rc;
    start = buf;
    while (*start != '\0' && isspace((unsigned char)*start))
        start++;
    if (*start == '\0')
    {
        buf[0] = '\0';
        return -3;
    }
    end = start + strlen(start);
    while (end > start && isspace((unsigned char)*(end - 1)))
        end--;
    *end = '\0';
    if (start != buf)
        memmove(buf, start, (size_t)(end - start) + 1);
    for (char *p = buf; *p != '\0'; p++)
    {
        if (isspace((unsigned char)*p))
            return -3;
    }
    return 0;
}

static int read_text(char *buf, size_t size)
{
    char *start;
    char *end;
    int rc = ui_read_line(buf, size);
    if (rc != 0)
        return rc;
    start = buf;
    while (*start != '\0' && isspace((unsigned char)*start))
        start++;
    if (*start == '\0')
    {
        buf[0] = '\0';
        return -3;
    }
    end = start + strlen(start);
    while (end > start && isspace((unsigned char)*(end - 1)))
        end--;
    *end = '\0';
    if (start != buf)
        memmove(buf, start, (size_t)(end - start) + 1);
    for (unsigned char *p = (unsigned char *)buf; *p != '\0'; p++)
    {
        if (*p < 0x20u || *p == 0x7fu)
            return -3;
    }
    return 0;
}

static int read_int(int *out)
{
    char buf[64];
    char *end = NULL;
    long val;
    if (ui_read_line(buf, sizeof(buf)) != 0)
        return -1;
    errno = 0;
    val = strtol(buf, &end, 10);
    if (errno != 0 || end == buf)
        return -1;
    while (*end != '\0' && isspace((unsigned char)*end))
        end++;
    if (*end != '\0' || val < INT_MIN || val > INT_MAX)
        return -1;
    *out = (int)val;
    return 0;
}

static int read_u32(uint32_t *out)
{
    char buf[64];
    if (ui_read_line(buf, sizeof(buf)) != 0)
        return -1;
    return parse_u32_exact(buf, out);
}

static int read_i64(int64_t *out)
{
    char buf[64];
    if (ui_read_line(buf, sizeof(buf)) != 0)
        return -1;
    return parse_i64_exact(buf, out);
}

static int read_date(Date *out)
{
    char buf[64];
    if (ui_read_line(buf, sizeof(buf)) != 0)
        return -1;
    return parse_date_str(buf, out);
}

static int confirm_action(const char *prompt)
{
    char buf[16];
    printf("%s", prompt);
    if (read_token(buf, sizeof(buf)) != 0)
        return 0;
    return str_casecmp(buf, "y") == 0 || str_casecmp(buf, "yes") == 0;
}

static void record_ledger(const char *data_dir, uint32_t acc_no, Date date,
                          const char *type, int64_t amount, int64_t balance_after,
                          const char *note)
{
    LedgerEntry entry;
    memset(&entry, 0, sizeof(entry));
    entry.acc_no = acc_no;
    entry.date = date;
    entry.amount = amount;
    entry.balance_after = balance_after;
    strncpy(entry.type, type, sizeof(entry.type) - 1);
    if (note != NULL)
        strncpy(entry.note, note, sizeof(entry.note) - 1);
    (void)ledger_append(data_dir, &entry);
}

static int prompt_post_action(void)
{
    int choice = -1;
    while (1)
    {
        printf("\nEnter 0 to return to main menu (or 1 to exit): ");
        if (read_int(&choice) != 0)
        {
            if (feof(stdin))
                return 0;
            printf("\nInvalid choice. Enter 0 to return or 1 to exit.\n");
            continue;
        }
        if (choice == 0)
            return 1;
        if (choice == 1)
            return 0;
        printf("\nInvalid choice. Enter 0 to return or 1 to exit.\n");
    }
}

static int prompt_not_found_action(void)
{
    int choice = -1;
    while (1)
    {
        printf("\nEnter 1 to try again or 0 to return to main menu: ");
        if (read_int(&choice) != 0)
        {
            if (feof(stdin))
                return 0;
            printf("\nInvalid choice. Enter 1 or 0.\n");
            continue;
        }
        if (choice == 0 || choice == 1)
            return choice;
        printf("\nInvalid choice. Enter 1 or 0.\n");
    }
}

static void print_corrupt_warning(size_t corrupt_count)
{
    for (size_t i = 0; i < corrupt_count; i++)
        printf("\nWarning: skipped a corrupted record line.\n");
}

static void print_account_details(const Account *rec)
{
    AccountType type = (AccountType)rec->type;
    const char *type_str = account_type_name(type);
    int rate = interest_rate_for_type(type);
    int months = interest_months_for_type(type);

    printf("\nAccount no.: %u\nName: %s\nStatus: %s\nDate of birth: %04u-%02u-%02u\nAge: %u\nAddress: %s\nCitizenship no: %s\nPhone number: %s\nType of account: %s\nBalance (Ugx): %" PRId64 "\nDate of deposit: %04u-%02u-%02u\nLast transaction date: %04u-%02u-%02u\n",
           rec->acc_no, rec->name,
           account_status_name((AccountStatus)rec->status),
           (unsigned)rec->dob.year, (unsigned)rec->dob.month, (unsigned)rec->dob.day,
           (unsigned)rec->age, rec->address, rec->citizenship, rec->phone,
           type_str != NULL ? type_str : "Unknown",
           rec->balance,
           (unsigned)rec->deposit_date.year, (unsigned)rec->deposit_date.month, (unsigned)rec->deposit_date.day,
           (unsigned)rec->last_tx_date.year, (unsigned)rec->last_tx_date.month, (unsigned)rec->last_tx_date.day);

    if (rec->status == ACC_STATUS_ACTIVE && account_is_fixed(type))
    {
        Date maturity = maturity_date_for_account(rec);
        int64_t intrst = interest_ugx(rec->balance, rate, months);
        printf("\nYou will get Ugx %" PRId64 " as interest on %04u-%02u-%02u\n",
               intrst, (unsigned)maturity.year, (unsigned)maturity.month, (unsigned)maturity.day);
    }
    else if (rec->status == ACC_STATUS_ACTIVE && type == ACC_SAVING)
    {
        int64_t intrst = interest_ugx(rec->balance, rate, months);
        printf("\nYou will get Ugx %" PRId64 " as interest on day %u of every month\n",
               intrst, (unsigned)rec->deposit_date.day);
    }
    else if (type == ACC_CURRENT)
    {
        printf("\nYou will get no interest\n");
    }
    printf("----------------------------------------\n");
}

static int handle_new_account(const char *data_dir)
{
    AccountList list;
    Account new_rec;
    size_t corrupt = 0;
    int lock_fd;
    int age_val = 0;
    int type_choice = 0;

    account_list_init(&list);
    memset(&new_rec, 0, sizeof(new_rec));

    lock_fd = storage_acquire_lock(data_dir);
    if (lock_fd < 0)
    {
        printf("\nUnable to acquire data file lock.\n");
        return 1;
    }
    if (storage_load_accounts(data_dir, &list, &corrupt) != 0)
    {
        storage_release_lock(lock_fd);
        printf("\nRecord file header is invalid or unsupported.\n");
        return 1;
    }
    print_corrupt_warning(corrupt);

    while (1)
    {
        printf("Create a new Sacco account\n");
        printf("\nEnter current date (yyyy-mm-dd, e.g. 2025-01-15): ");
        if (read_date(&new_rec.deposit_date) != 0)
        {
            printf("\nInvalid current date. Use yyyy-mm-dd format.\n");
            account_list_free(&list);
            storage_release_lock(lock_fd);
            return 1;
        }
        printf("\nEnter account number (0 for automatic): ");
        if (read_u32(&new_rec.acc_no) != 0)
        {
            printf("\nInvalid account number. Enter 0 or a positive integer.\n");
            account_list_free(&list);
            storage_release_lock(lock_fd);
            return 1;
        }
        if (new_rec.acc_no == 0)
        {
            new_rec.acc_no = account_list_next_id(&list);
            printf("Assigned account number: %u\n", new_rec.acc_no);
            break;
        }
        if (account_list_find(&list, new_rec.acc_no) != NULL)
        {
            printf("Account number already in use.\n");
            continue;
        }
        break;
    }
    new_rec.last_tx_date = new_rec.deposit_date;
    new_rec.status = (uint8_t)ACC_STATUS_ACTIVE;

    printf("\nEnter name: ");
    if (read_text(new_rec.name, sizeof(new_rec.name)) != 0)
    {
        printf("\nInvalid name.\n");
        account_list_free(&list);
        storage_release_lock(lock_fd);
        return 1;
    }
    printf("\nEnter date of birth (yyyy-mm-dd, e.g. 1995-05-20): ");
    if (read_date(&new_rec.dob) != 0)
    {
        printf("\nInvalid date of birth. Use yyyy-mm-dd format.\n");
        account_list_free(&list);
        storage_release_lock(lock_fd);
        return 1;
    }
    printf("\nEnter age: ");
    if (read_int(&age_val) != 0 || !is_valid_age(age_val, new_rec.dob, new_rec.deposit_date))
    {
        printf("\nInvalid age for the provided date of birth.\n");
        account_list_free(&list);
        storage_release_lock(lock_fd);
        return 1;
    }
    new_rec.age = (uint8_t)age_val;
    printf("\nEnter address: ");
    if (read_text(new_rec.address, sizeof(new_rec.address)) != 0)
    {
        printf("\nInvalid address.\n");
        account_list_free(&list);
        storage_release_lock(lock_fd);
        return 1;
    }
    printf("\nEnter citizenship number: ");
    if (read_token(new_rec.citizenship, sizeof(new_rec.citizenship)) != 0 ||
        !is_valid_citizenship(new_rec.citizenship))
    {
        printf("\nInvalid citizenship number.\n");
        account_list_free(&list);
        storage_release_lock(lock_fd);
        return 1;
    }
    printf("\nEnter phone number: ");
    if (read_token(new_rec.phone, sizeof(new_rec.phone)) != 0 || !is_valid_phone(new_rec.phone))
    {
        printf("\nInvalid phone number.\n");
        account_list_free(&list);
        storage_release_lock(lock_fd);
        return 1;
    }
    printf("\nEnter amount to deposit (Ugx): ");
    if (read_i64(&new_rec.balance) != 0 || !is_valid_amount(new_rec.balance))
    {
        printf("\nInvalid deposit amount. Must be greater than zero.\n");
        account_list_free(&list);
        storage_release_lock(lock_fd);
        return 1;
    }
    printf("\nType of account:\n  1. Saving\n  2. Current\n  3. Fixed1 (1 year)\n  4. Fixed2 (2 years)\n  5. Fixed3 (3 years)\n\nEnter choice (1-5): ");
    if (read_int(&type_choice) != 0 || account_type_name((AccountType)type_choice) == NULL)
    {
        printf("\nInvalid account type choice.\n");
        account_list_free(&list);
        storage_release_lock(lock_fd);
        return 1;
    }
    new_rec.type = (uint8_t)type_choice;

    if (account_list_push(&list, &new_rec) != 0 || storage_save_accounts(data_dir, &list) != 0)
    {
        auth_secure_zero(&new_rec, sizeof(new_rec));
        account_list_free(&list);
        storage_release_lock(lock_fd);
        printf("\nError writing account record.\n");
        return 1;
    }
    record_ledger(data_dir, new_rec.acc_no, new_rec.deposit_date,
                  "opening", new_rec.balance, new_rec.balance, "initial_deposit");
    storage_release_lock(lock_fd);
    audit_log_event(data_dir, "account_create", (int64_t)new_rec.acc_no,
                    account_type_name((AccountType)new_rec.type));
    auth_secure_zero(&new_rec, sizeof(new_rec));
    account_list_free(&list);
    printf("\nAccount created successfully.");
    return prompt_post_action();
}

static int handle_edit_account(const char *data_dir)
{
    while (1)
    {
        AccountList list;
        size_t corrupt = 0;
        uint32_t target_acc = 0;
        Account *rec;
        int choice;
        int lock_fd = storage_acquire_lock(data_dir);
        if (lock_fd < 0)
        {
            printf("\nUnable to acquire data file lock.\n");
            return 1;
        }
        if (storage_load_accounts(data_dir, &list, &corrupt) != 0)
        {
            storage_release_lock(lock_fd);
            printf("\nRecord file header is invalid or unsupported.\n");
            return 1;
        }
        if (list.count == 0 && corrupt == 0)
        {
            account_list_free(&list);
            storage_release_lock(lock_fd);
            printf("\nNo records found yet.\n");
            return 1;
        }
        print_corrupt_warning(corrupt);

        printf("\nEnter the account number to update (0 to cancel): ");
        if (read_u32(&target_acc) != 0 || target_acc == 0)
        {
            account_list_free(&list);
            storage_release_lock(lock_fd);
            return 1;
        }
        rec = account_list_find_mut(&list, target_acc);
        if (rec == NULL)
        {
            int next;
            account_list_free(&list);
            storage_release_lock(lock_fd);
            printf("\nRecord not found.\n");
            next = prompt_not_found_action();
            if (next == 1)
                continue;
            return 1;
        }

        printf("\nWhich information do you want to change?\n1. Address\n2. Phone number\n3. Member name\n4. Close account\n0. Cancel\n\nEnter choice: ");
        if (read_int(&choice) != 0)
            choice = -1;
        if (choice == 0)
        {
            account_list_free(&list);
            storage_release_lock(lock_fd);
            return 1;
        }
        if (choice == 1)
        {
            char new_addr[ACCOUNT_ADDRESS_MAX];
            printf("Enter new address: ");
            if (read_text(new_addr, sizeof(new_addr)) != 0)
                printf("Invalid address. Record was not modified.\n");
            else
            {
                strncpy(rec->address, new_addr, sizeof(rec->address) - 1);
                rec->address[sizeof(rec->address) - 1] = '\0';
                if (storage_save_accounts(data_dir, &list) != 0)
                {
                    account_list_free(&list);
                    storage_release_lock(lock_fd);
                    printf("\nError updating record file. Original data was preserved.\n");
                    return 1;
                }
                audit_log_event(data_dir, "account_edit_address", (int64_t)rec->acc_no, "ok");
                printf("Changes saved.");
            }
        }
        else if (choice == 2)
        {
            char new_phone[ACCOUNT_PHONE_MAX];
            printf("Enter new phone number: ");
            if (read_token(new_phone, sizeof(new_phone)) != 0 || !is_valid_phone(new_phone))
                printf("Invalid phone number. Record was not modified.\n");
            else
            {
                strncpy(rec->phone, new_phone, sizeof(rec->phone) - 1);
                rec->phone[sizeof(rec->phone) - 1] = '\0';
                if (storage_save_accounts(data_dir, &list) != 0)
                {
                    account_list_free(&list);
                    storage_release_lock(lock_fd);
                    printf("\nError updating record file. Original data was preserved.\n");
                    return 1;
                }
                audit_log_event(data_dir, "account_edit_phone", (int64_t)rec->acc_no, "ok");
                printf("Changes saved.");
            }
        }
        else if (choice == 3)
        {
            char new_name[ACCOUNT_NAME_MAX];
            printf("Enter new member name: ");
            if (read_text(new_name, sizeof(new_name)) != 0)
                printf("Invalid name. Record was not modified.\n");
            else
            {
                strncpy(rec->name, new_name, sizeof(rec->name) - 1);
                rec->name[sizeof(rec->name) - 1] = '\0';
                if (storage_save_accounts(data_dir, &list) != 0)
                {
                    account_list_free(&list);
                    storage_release_lock(lock_fd);
                    printf("\nError updating record file. Original data was preserved.\n");
                    return 1;
                }
                audit_log_event(data_dir, "account_edit_name", (int64_t)rec->acc_no, "ok");
                printf("Changes saved.");
            }
        }
        else if (choice == 4)
        {
            if (rec->status == ACC_STATUS_CLOSED)
                printf("Account is already closed.\n");
            else if (rec->balance != 0)
                printf("Account balance must be zero before closing.\n");
            else if (confirm_action("Confirm closing this account (y/n): "))
            {
                Date today = today_utc_date();
                rec->status = (uint8_t)ACC_STATUS_CLOSED;
                rec->last_tx_date = today;
                if (storage_save_accounts(data_dir, &list) != 0)
                {
                    account_list_free(&list);
                    storage_release_lock(lock_fd);
                    printf("\nError updating record file. Original data was preserved.\n");
                    return 1;
                }
                record_ledger(data_dir, rec->acc_no, today, "close", 0, 0, "account_closed");
                audit_log_event(data_dir, "account_close", (int64_t)rec->acc_no, "closed");
                printf("Account closed and archived.\n");
            }
            else
            {
                printf("Close cancelled.\n");
            }
        }
        else
        {
            printf("Invalid choice. Record was not modified.\n");
        }
        account_list_free(&list);
        storage_release_lock(lock_fd);
        return prompt_post_action();
    }
}

static int handle_transaction(const char *data_dir)
{
    while (1)
    {
        AccountList list;
        size_t corrupt = 0;
        uint32_t target_acc = 0;
        Account *rec;
        int choice;
        int64_t tx_amt = 0;
        int64_t updated_amt = 0;
        int lock_fd = storage_acquire_lock(data_dir);
        if (lock_fd < 0)
        {
            printf("\nUnable to acquire data file lock.\n");
            return 1;
        }
        if (storage_load_accounts(data_dir, &list, &corrupt) != 0)
        {
            storage_release_lock(lock_fd);
            printf("\nRecord file header is invalid or unsupported.\n");
            return 1;
        }
        if (list.count == 0 && corrupt == 0)
        {
            account_list_free(&list);
            storage_release_lock(lock_fd);
            printf("\nNo records found yet.\n");
            return 1;
        }
        print_corrupt_warning(corrupt);

        printf("Enter the account number (0 to cancel): ");
        if (read_u32(&target_acc) != 0 || target_acc == 0)
        {
            account_list_free(&list);
            storage_release_lock(lock_fd);
            return 1;
        }
        rec = account_list_find_mut(&list, target_acc);
        if (rec == NULL)
        {
            int next;
            account_list_free(&list);
            storage_release_lock(lock_fd);
            printf("\nRecord not found.\n");
            next = prompt_not_found_action();
            if (next == 1)
                continue;
            return 1;
        }
        if (rec->status == ACC_STATUS_CLOSED)
        {
            account_list_free(&list);
            storage_release_lock(lock_fd);
            printf("\nTransactions are not allowed on closed accounts.\n");
            return 1;
        }
        if (account_is_fixed((AccountType)rec->type))
        {
            account_list_free(&list);
            storage_release_lock(lock_fd);
            audit_log_event(data_dir, "fixed_tx_blocked", (int64_t)target_acc, "blocked");
            printf("\nYou cannot deposit, withdraw, or transfer on fixed accounts.\n");
            return 1;
        }

        printf("\nChoose transaction:\n1. Deposit\n2. Withdraw\n3. Transfer to another account\n4. Post monthly interest (saving accounts)\n\nEnter choice: ");
        if (read_int(&choice) != 0)
            choice = -1;
        if (choice == 1)
        {
            printf("Enter amount to deposit (Ugx): ");
            if (read_i64(&tx_amt) != 0 || !is_valid_amount(tx_amt))
                printf("\nInvalid deposit amount. Transaction cancelled.\n");
            else if (safe_add_i64(rec->balance, tx_amt, &updated_amt) != 0 || updated_amt > MAX_AMOUNT_UGX)
                printf("\nDeposit amount exceeds allowed balance. Transaction cancelled.\n");
            else
            {
                Date today = today_utc_date();
                rec->balance = updated_amt;
                rec->last_tx_date = today;
                if (storage_save_accounts(data_dir, &list) != 0)
                {
                    account_list_free(&list);
                    storage_release_lock(lock_fd);
                    printf("\nError updating record file. Original data was preserved.\n");
                    return 1;
                }
                record_ledger(data_dir, rec->acc_no, today, "deposit", tx_amt, rec->balance, "cash_deposit");
                audit_log_event(data_dir, "deposit", (int64_t)rec->acc_no, "ok");
                printf("\nDeposit successful. New balance (Ugx): %" PRId64 "\n", rec->balance);
            }
        }
        else if (choice == 2)
        {
            printf("Enter amount to withdraw (Ugx): ");
            if (read_i64(&tx_amt) != 0 || !is_valid_amount(tx_amt))
                printf("\nInvalid withdrawal amount. Transaction cancelled.\n");
            else if (tx_amt > rec->balance || safe_sub_i64(rec->balance, tx_amt, &updated_amt) != 0)
            {
                audit_log_event(data_dir, "withdraw_denied", (int64_t)rec->acc_no, "insufficient_balance");
                printf("\nInsufficient balance. Withdrawal cancelled.\n");
            }
            else
            {
                Date today = today_utc_date();
                rec->balance = updated_amt;
                rec->last_tx_date = today;
                if (storage_save_accounts(data_dir, &list) != 0)
                {
                    account_list_free(&list);
                    storage_release_lock(lock_fd);
                    printf("\nError updating record file. Original data was preserved.\n");
                    return 1;
                }
                record_ledger(data_dir, rec->acc_no, today, "withdraw", tx_amt, rec->balance, "cash_withdrawal");
                audit_log_event(data_dir, "withdraw", (int64_t)rec->acc_no, "ok");
                printf("\nWithdrawal successful. New balance (Ugx): %" PRId64 "\n", rec->balance);
            }
        }
        else if (choice == 3)
        {
            uint32_t dest_acc_no = 0;
            Account *dest;
            int64_t new_src = 0;
            int64_t new_dst = 0;
            printf("Enter destination account number: ");
            if (read_u32(&dest_acc_no) != 0 || dest_acc_no == target_acc)
                printf("\nInvalid destination account number.\n");
            else if ((dest = account_list_find_mut(&list, dest_acc_no)) == NULL)
                printf("\nDestination account not found.\n");
            else if (dest->status == ACC_STATUS_CLOSED)
                printf("\nDestination account is closed.\n");
            else if (account_is_fixed((AccountType)dest->type))
                printf("\nCannot transfer into a fixed account.\n");
            else
            {
                printf("Enter amount to transfer (Ugx): ");
                if (read_i64(&tx_amt) != 0 || !is_valid_amount(tx_amt))
                    printf("\nInvalid transfer amount. Transfer cancelled.\n");
                else if (tx_amt > rec->balance || safe_sub_i64(rec->balance, tx_amt, &new_src) != 0)
                    printf("\nInsufficient balance. Transfer cancelled.\n");
                else if (safe_add_i64(dest->balance, tx_amt, &new_dst) != 0 || new_dst > MAX_AMOUNT_UGX)
                    printf("\nTransfer exceeds destination balance limit. Transfer cancelled.\n");
                else
                {
                    Date today = today_utc_date();
                    char note_out[LEDGER_NOTE_MAX];
                    char note_in[LEDGER_NOTE_MAX];
                    rec->balance = new_src;
                    rec->last_tx_date = today;
                    dest->balance = new_dst;
                    dest->last_tx_date = today;
                    if (storage_save_accounts(data_dir, &list) != 0)
                    {
                        account_list_free(&list);
                        storage_release_lock(lock_fd);
                        printf("\nError updating record file. Original data was preserved.\n");
                        return 1;
                    }
                    snprintf(note_out, sizeof(note_out), "to_account_%u", dest->acc_no);
                    snprintf(note_in, sizeof(note_in), "from_account_%u", rec->acc_no);
                    record_ledger(data_dir, rec->acc_no, today, "transfer_out", tx_amt, rec->balance, note_out);
                    record_ledger(data_dir, dest->acc_no, today, "transfer_in", tx_amt, dest->balance, note_in);
                    audit_log_event(data_dir, "transfer", (int64_t)rec->acc_no, note_out);
                    printf("\nTransfer successful. New source balance (Ugx): %" PRId64 "\n", rec->balance);
                }
            }
        }
        else if (choice == 4)
        {
            if ((AccountType)rec->type != ACC_SAVING)
                printf("\nMonthly interest posting applies only to saving accounts.\n");
            else
            {
                int rate = interest_rate_for_type(ACC_SAVING);
                int64_t posted = interest_ugx(rec->balance, rate, 1);
                if (posted <= 0)
                    printf("\nNo interest accrued on current balance.\n");
                else if (safe_add_i64(rec->balance, posted, &updated_amt) != 0 || updated_amt > MAX_AMOUNT_UGX)
                    printf("\nInterest posting exceeds allowed balance.\n");
                else
                {
                    Date today = today_utc_date();
                    rec->balance = updated_amt;
                    rec->last_tx_date = today;
                    if (storage_save_accounts(data_dir, &list) != 0)
                    {
                        account_list_free(&list);
                        storage_release_lock(lock_fd);
                        printf("\nError updating record file. Original data was preserved.\n");
                        return 1;
                    }
                    record_ledger(data_dir, rec->acc_no, today, "interest", posted, rec->balance, "monthly_saving_interest");
                    audit_log_event(data_dir, "interest_post", (int64_t)rec->acc_no, "ok");
                    printf("\nPosted interest (Ugx): %" PRId64 ". New balance (Ugx): %" PRId64 "\n", posted, rec->balance);
                }
            }
        }
        else
        {
            printf("\nInvalid choice. No transaction made.\n");
        }
        account_list_free(&list);
        storage_release_lock(lock_fd);
        return prompt_post_action();
    }
}

static int handle_view_account(const char *data_dir)
{
    while (1)
    {
        AccountList list;
        size_t corrupt = 0;
        int choice;
        uint32_t target_acc = 0;
        char target_name[ACCOUNT_NAME_MAX];
        int found = 0;

        if (storage_load_accounts(data_dir, &list, &corrupt) != 0)
        {
            printf("\nRecord file header is invalid or unsupported.\n");
            return 1;
        }
        if (list.count == 0 && corrupt == 0)
        {
            account_list_free(&list);
            printf("\nNo records found yet.\n");
            return 1;
        }
        print_corrupt_warning(corrupt);

        printf("Check account by:\n1. Account number\n2. Name\n0. Cancel\nEnter choice: ");
        if (read_int(&choice) != 0)
            choice = -1;
        if (choice == 0)
        {
            account_list_free(&list);
            return 1;
        }
        if (choice == 1)
        {
            printf("Enter account number: ");
            if (read_u32(&target_acc) != 0)
            {
                account_list_free(&list);
                return 1;
            }
        }
        else if (choice == 2)
        {
            printf("Enter name: ");
            if (read_text(target_name, sizeof(target_name)) != 0)
            {
                account_list_free(&list);
                return 1;
            }
        }

        if (choice == 1 || choice == 2)
        {
            for (size_t i = 0; i < list.count; i++)
            {
                const Account *rec = &list.items[i];
                if ((choice == 1 && rec->acc_no == target_acc) ||
                    (choice == 2 && str_casecmp(rec->name, target_name) == 0))
                {
                    found = 1;
                    print_account_details(rec);
                }
            }
        }
        account_list_free(&list);

        if (!found)
        {
            int next;
            printf("\nRecord not found.\n");
            next = prompt_not_found_action();
            if (next == 1)
                continue;
            return 1;
        }
        return prompt_post_action();
    }
}

static int handle_delete_account(const char *data_dir)
{
    while (1)
    {
        AccountList list;
        size_t corrupt = 0;
        uint32_t target_acc = 0;
        size_t match_idx = 0;
        int found = 0;
        int lock_fd = storage_acquire_lock(data_dir);
        if (lock_fd < 0)
        {
            printf("\nUnable to acquire data file lock.\n");
            return 1;
        }
        if (storage_load_accounts(data_dir, &list, &corrupt) != 0)
        {
            storage_release_lock(lock_fd);
            printf("\nRecord file header is invalid or unsupported.\n");
            return 1;
        }
        if (list.count == 0 && corrupt == 0)
        {
            account_list_free(&list);
            storage_release_lock(lock_fd);
            printf("\nNo records found yet.\n");
            return 1;
        }
        print_corrupt_warning(corrupt);

        printf("Enter the account number to delete (0 to cancel): ");
        if (read_u32(&target_acc) != 0 || target_acc == 0)
        {
            account_list_free(&list);
            storage_release_lock(lock_fd);
            return 1;
        }
        for (size_t i = 0; i < list.count; i++)
        {
            if (list.items[i].acc_no == target_acc)
            {
                match_idx = i;
                found = 1;
                break;
            }
        }
        if (!found)
        {
            int next;
            account_list_free(&list);
            storage_release_lock(lock_fd);
            printf("\nRecord not found.\n");
            next = prompt_not_found_action();
            if (next == 1)
                continue;
            return 1;
        }

        if (confirm_action("Confirm delete of this account (y/n): "))
        {
            (void)account_list_remove_at(&list, match_idx);
            if (storage_save_accounts(data_dir, &list) != 0)
            {
                account_list_free(&list);
                storage_release_lock(lock_fd);
                printf("\nError updating record file. Original data was preserved.\n");
                return 1;
            }
            audit_log_event(data_dir, "account_delete", (int64_t)target_acc, "confirmed");
            printf("\nRecord deleted successfully.\n");
        }
        else
        {
            audit_log_event(data_dir, "account_delete_cancel", (int64_t)target_acc, "cancelled");
            printf("\nDeletion cancelled. Record kept.\n");
        }
        account_list_free(&list);
        storage_release_lock(lock_fd);
        return prompt_post_action();
    }
}

static int handle_list_accounts(const char *data_dir)
{
    AccountList list;
    size_t corrupt = 0;
    const size_t page_size = 20;
    size_t page = 0;
    int64_t total_balance = 0;
    int overflow = 0;

    if (storage_load_accounts(data_dir, &list, &corrupt) != 0)
    {
        printf("\nRecord file header is invalid or unsupported.\n");
        return prompt_post_action();
    }
    print_corrupt_warning(corrupt);
    if (list.count == 0)
    {
        printf("\nNo records found.\n");
        account_list_free(&list);
        return prompt_post_action();
    }

    for (size_t i = 0; i < list.count; i++)
    {
        if (safe_add_i64(total_balance, list.items[i].balance, &total_balance) != 0)
            overflow = 1;
    }

    while (1)
    {
        size_t start = page * page_size;
        size_t end = start + page_size;
        if (end > list.count)
            end = list.count;

        printf("\n%-10s  %-20s  %-20s  %-15s  %-7s  %-6s  %14s\n",
               "Account", "Name", "Address", "Phone", "Type", "Status", "Balance (Ugx)");
        printf("--------------------------------------------------------------------------------------------------------\n");
        for (size_t i = start; i < end; i++)
        {
            const Account *rec = &list.items[i];
            const char *type_str = account_type_name((AccountType)rec->type);
            printf("%-10u  %-20.20s  %-20.20s  %-15.15s  %-7s  %-6s  %14" PRId64 "\n",
                   rec->acc_no, rec->name, rec->address, rec->phone,
                   type_str != NULL ? type_str : "unknown",
                   account_status_name((AccountStatus)rec->status),
                   rec->balance);
        }
        printf("--------------------------------------------------------------------------------------------------------\n");
        if (overflow)
            printf("Showing %zu to %zu of %zu accounts | Total balance (Ugx): overflow\n", start + 1, end, list.count);
        else
            printf("Showing %zu to %zu of %zu accounts | Total balance (Ugx): %" PRId64 "\n", start + 1, end, list.count, total_balance);

        if (list.count <= page_size)
            break;

        {
            char cmd[16];
            printf("\nEnter n for next page, p for previous page, or 0 to return to main menu: ");
            if (read_token(cmd, sizeof(cmd)) != 0 || strcmp(cmd, "0") == 0)
                break;
            if (str_casecmp(cmd, "n") == 0 && end < list.count)
                page++;
            else if (str_casecmp(cmd, "p") == 0 && page > 0)
                page--;
            else
                printf("\nInvalid page option.\n");
        }
    }

    account_list_free(&list);
    return prompt_post_action();
}

static int handle_reports(const char *data_dir)
{
    AccountList list;
    size_t corrupt = 0;
    int choice;

    if (storage_load_accounts(data_dir, &list, &corrupt) != 0)
    {
        printf("\nRecord file header is invalid or unsupported.\n");
        return 1;
    }
    print_corrupt_warning(corrupt);

    printf("Reports and export:\n1. Summary dashboard\n2. Account statement\n3. Export comma-separated report\n\nEnter choice: ");
    if (read_int(&choice) != 0)
        choice = -1;

    if (choice == 1)
    {
        size_t active_count = 0;
        size_t closed_count = 0;
        size_t type_counts[6] = {0};
        int64_t total_balance = 0;
        int overflow = 0;

        for (size_t i = 0; i < list.count; i++)
        {
            const Account *r = &list.items[i];
            if (r->status == ACC_STATUS_CLOSED)
                closed_count++;
            else
                active_count++;
            if (r->type <= ACC_FIXED3)
                type_counts[r->type]++;
            if (safe_add_i64(total_balance, r->balance, &total_balance) != 0)
                overflow = 1;
        }
        printf("\nSummary dashboard\n");
        printf("Total accounts: %zu (active: %zu, closed: %zu)\n", list.count, active_count, closed_count);
        printf("Saving: %zu, Current: %zu, Fixed1: %zu, Fixed2: %zu, Fixed3: %zu\n",
               type_counts[ACC_SAVING], type_counts[ACC_CURRENT],
               type_counts[ACC_FIXED1], type_counts[ACC_FIXED2], type_counts[ACC_FIXED3]);
        if (overflow)
            printf("Total deposits (Ugx): overflow\n");
        else
            printf("Total deposits (Ugx): %" PRId64 "\n", total_balance);
    }
    else if (choice == 2)
    {
        uint32_t acc_no = 0;
        LedgerList ledger;
        printf("Enter account number: ");
        if (read_u32(&acc_no) != 0)
        {
            account_list_free(&list);
            return 1;
        }
        if (ledger_load_for_account(data_dir, acc_no, &ledger) != 0)
            printf("\nUnable to read transaction ledger.\n");
        else if (ledger.count == 0)
            printf("\nNo transactions found for account %u.\n", acc_no);
        else
        {
            printf("\nStatement for account %u:\n", acc_no);
            printf("Date        Type          Amount (Ugx)   Balance (Ugx)  Note\n");
            for (size_t i = 0; i < ledger.count; i++)
            {
                const LedgerEntry *e = &ledger.items[i];
                printf("%04u-%02u-%02u  %-12s  %12" PRId64 "  %14" PRId64 "  %s\n",
                       (unsigned)e->date.year, (unsigned)e->date.month, (unsigned)e->date.day,
                       e->type, e->amount, e->balance_after, e->note);
            }
        }
        ledger_list_free(&ledger);
    }
    else if (choice == 3)
    {
        char out_path[512];
        if (storage_export_csv(data_dir, &list, out_path, sizeof(out_path)) == 0)
        {
            audit_log_event(data_dir, "export_csv", -1, "ok");
            printf("\nExported report to %s\n", out_path);
        }
        else
        {
            printf("\nFailed to export report.\n");
        }
    }
    else
    {
        printf("\nInvalid choice.\n");
    }

    account_list_free(&list);
    return prompt_post_action();
}

static int handle_change_password(const char *data_dir)
{
    char current[MAX_PASSWORD_LEN + 1];
    int rc = auth_read_password("\nEnter current password: ", current, sizeof(current));
    if (rc != 0)
    {
        auth_secure_zero(current, sizeof(current));
        printf("\nInvalid input.\n");
    }
    else
    {
        int ok = auth_verify_password(data_dir, current);
        auth_secure_zero(current, sizeof(current));
        if (ok != 1)
        {
            audit_log_event(data_dir, "password_change_fail", -1, "wrong_current");
            printf("\nCurrent password is incorrect.\n");
        }
        else if (auth_setup_password(data_dir) != 0)
        {
            audit_log_event(data_dir, "password_change_fail", -1, "setup_aborted");
            printf("\nPassword was not changed.\n");
        }
        else
        {
            audit_log_event(data_dir, "password_change_ok", -1, "updated");
        }
    }
    return 1;
}

int ui_run_app(const char *data_dir)
{
    int running = 1;
    while (running)
    {
        int choice = -1;
        printf("\nKarugutu savings and credit cooperative society\n");
        printf("Account management system\n\n");
        printf("Main menu:\n");
        printf("  1. Open new account\n");
        printf("  2. Update existing account\n");
        printf("  3. Make transaction\n");
        printf("  4. View account details\n");
        printf("  5. Delete account\n");
        printf("  6. View client list\n");
        printf("  7. Reports and export\n");
        printf("  8. Change password\n");
        printf("  9. Exit\n\n");
        printf("Enter your choice: ");
        if (read_int(&choice) != 0)
        {
            if (feof(stdin))
                break;
            printf("\nInvalid choice. Please enter a number from 1 to 9.\n");
            continue;
        }

        switch (choice)
        {
            case 1: running = handle_new_account(data_dir); break;
            case 2: running = handle_edit_account(data_dir); break;
            case 3: running = handle_transaction(data_dir); break;
            case 4: running = handle_view_account(data_dir); break;
            case 5: running = handle_delete_account(data_dir); break;
            case 6: running = handle_list_accounts(data_dir); break;
            case 7: running = handle_reports(data_dir); break;
            case 8: running = handle_change_password(data_dir); break;
            case 9: running = 0; break;
            default:
                printf("\nInvalid choice. Please enter a number from 1 to 9.\n");
                break;
        }
    }
    printf("\nThank you for using Karugutu Sacco.\n\n");
    return 0;
}
