#if !defined(_WIN32)
#define _POSIX_C_SOURCE 200809L
#endif

#include "ui.h"

#include "account.h"
#include "audit.h"
#include "auth.h"
#include "auth_crypto.h"
#include "interest.h"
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

static int prompt_post_action(void)
{
    int choice = -1;
    while (1)
    {
        printf("\n\nEnter 1 to go to Main Menu and 0 to Exit: ");
        if (read_int(&choice) != 0)
        {
            if (feof(stdin))
                return 0;
            printf("\nInvalid choice. Enter 1 or 0.\n");
            continue;
        }
        ui_clear_screen();
        if (choice == 1)
            return 1;
        if (choice == 0)
            return 0;
        printf("\nInvalid choice. Enter 1 or 0.\n");
    }
}

static int prompt_not_found_action(void)
{
    int choice = -1;
    while (1)
    {
        printf("\nEnter 0 to Try Again, 1 to return to Main Menu and 2 to Exit: ");
        if (read_int(&choice) != 0)
        {
            if (feof(stdin))
                return 2;
            printf("\nInvalid choice. Enter 0, 1, or 2.\n");
            continue;
        }
        ui_clear_screen();
        if (choice == 0 || choice == 1 || choice == 2)
            return choice;
        printf("\nInvalid choice. Enter 0, 1, or 2.\n");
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

    printf("\nAccount No.: %u\nName: %s\nDate of Birth: %u/%u/%u\nAge: %u\nAddress: %s\nCitizenship No: %s\nPhone Number: %s\nType Of Account: %s\nAmount deposited (UGX): %" PRId64 "\nDate Of Deposit: %u/%u/%u\nLast Transaction Date: %u/%u/%u\n",
           rec->acc_no, rec->name,
           (unsigned)rec->dob.month, (unsigned)rec->dob.day, (unsigned)rec->dob.year,
           (unsigned)rec->age, rec->address, rec->citizenship, rec->phone,
           type_str != NULL ? type_str : "Unknown",
           rec->balance,
           (unsigned)rec->deposit_date.month, (unsigned)rec->deposit_date.day, (unsigned)rec->deposit_date.year,
           (unsigned)rec->last_tx_date.month, (unsigned)rec->last_tx_date.day, (unsigned)rec->last_tx_date.year);

    if (account_is_fixed(type))
    {
        Date maturity = maturity_date_for_account(rec);
        int64_t intrst = interest_ugx(rec->balance, rate, months);
        printf("\nYou will get UGX %" PRId64 " as Interest on %u/%u/%u\n",
               intrst, (unsigned)maturity.month, (unsigned)maturity.day, (unsigned)maturity.year);
    }
    else if (type == ACC_SAVING)
    {
        int64_t intrst = interest_ugx(rec->balance, rate, months);
        printf("\nYou will get UGX %" PRId64 " as Interest on %u of every month\n",
               intrst, (unsigned)rec->deposit_date.day);
    }
    else if (type == ACC_CURRENT)
    {
        printf("\nYou will get no Interest\n");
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
        ui_clear_screen();
        printf("\t\t\tCreate a New Sacco Account");
        printf("\n\n\nEnter Current Date (MM/DD/YYYY): ");
        if (read_date(&new_rec.deposit_date) != 0)
        {
            printf("\nInvalid current date.\n");
            account_list_free(&list);
            storage_release_lock(lock_fd);
            return 1;
        }
        printf("\nEnter Account Number: ");
        if (read_u32(&new_rec.acc_no) != 0 || new_rec.acc_no == 0)
        {
            printf("\nInvalid account number. Must be a positive integer.\n");
            account_list_free(&list);
            storage_release_lock(lock_fd);
            return 1;
        }
        if (account_list_find(&list, new_rec.acc_no) != NULL)
        {
            printf("Account No. Already in Use!\n");
            continue;
        }
        break;
    }
    new_rec.last_tx_date = new_rec.deposit_date;
    new_rec.status = (uint8_t)ACC_STATUS_ACTIVE;

    printf("\nEnter Name: ");
    if (read_text(new_rec.name, sizeof(new_rec.name)) != 0)
    {
        printf("\nInvalid name.\n");
        account_list_free(&list);
        storage_release_lock(lock_fd);
        return 1;
    }
    printf("\nEnter Date of Birth (MM/DD/YYYY): ");
    if (read_date(&new_rec.dob) != 0)
    {
        printf("\nInvalid date of birth.\n");
        account_list_free(&list);
        storage_release_lock(lock_fd);
        return 1;
    }
    printf("\nEnter Age: ");
    if (read_int(&age_val) != 0 || !is_valid_age(age_val, new_rec.dob, new_rec.deposit_date))
    {
        printf("\nInvalid age for the provided date of birth.\n");
        account_list_free(&list);
        storage_release_lock(lock_fd);
        return 1;
    }
    new_rec.age = (uint8_t)age_val;
    printf("\nEnter Address: ");
    if (read_text(new_rec.address, sizeof(new_rec.address)) != 0)
    {
        printf("\nInvalid address.\n");
        account_list_free(&list);
        storage_release_lock(lock_fd);
        return 1;
    }
    printf("\nEnter Citizenship Number: ");
    if (read_token(new_rec.citizenship, sizeof(new_rec.citizenship)) != 0 ||
        !is_valid_citizenship(new_rec.citizenship))
    {
        printf("\nInvalid citizenship number.\n");
        account_list_free(&list);
        storage_release_lock(lock_fd);
        return 1;
    }
    printf("\nEnter Phone Number: ");
    if (read_token(new_rec.phone, sizeof(new_rec.phone)) != 0 || !is_valid_phone(new_rec.phone))
    {
        printf("\nInvalid phone number.\n");
        account_list_free(&list);
        storage_release_lock(lock_fd);
        return 1;
    }
    printf("\nEnter Amount to Deposit (UGX): ");
    if (read_i64(&new_rec.balance) != 0 || !is_valid_amount(new_rec.balance))
    {
        printf("\nInvalid deposit amount. Must be greater than zero.\n");
        account_list_free(&list);
        storage_release_lock(lock_fd);
        return 1;
    }
    printf("\nType of Account:\n\t1. Saving\n\t2. Current\n\t3. Fixed1 (for 1 Year)\n\t4. Fixed2 (for 2 Years)\n\t5. Fixed3 (for 3 Years)\n\n\tEnter Your Choice (1-5): ");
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
    storage_release_lock(lock_fd);
    audit_log_event(data_dir, "account_create", (int64_t)new_rec.acc_no,
                    account_type_name((AccountType)new_rec.type));
    auth_secure_zero(&new_rec, sizeof(new_rec));
    account_list_free(&list);
    printf("\nAccount Created Successfully!");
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

        printf("\nEnter the Account No. of the Client whose Info you want to change: ");
        if (read_u32(&target_acc) != 0)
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
            ui_clear_screen();
            printf("\nRecord not Found!\n");
            next = prompt_not_found_action();
            if (next == 0)
                continue;
            return next == 1 ? 1 : 0;
        }

        printf("\nWhich Information do you want to Change? \n1. Address\n2. Phone Number \n\nEnter Your Choice: ");
        if (read_int(&choice) != 0)
            choice = -1;
        ui_clear_screen();
        if (choice == 1)
        {
            char new_addr[ACCOUNT_ADDRESS_MAX];
            printf("Enter New Address: ");
            if (read_text(new_addr, sizeof(new_addr)) != 0)
            {
                printf("Invalid address. Record was not modified.\n");
            }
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
                printf("Changes Saved!");
            }
        }
        else if (choice == 2)
        {
            char new_phone[ACCOUNT_PHONE_MAX];
            printf("Enter New Phone Number: ");
            if (read_token(new_phone, sizeof(new_phone)) != 0 || !is_valid_phone(new_phone))
            {
                printf("Invalid phone number. Record was not modified.\n");
            }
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
                printf("Changes Saved!");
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
        int modified = 0;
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

        printf("Enter the Account No. of the Client: ");
        if (read_u32(&target_acc) != 0)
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
            printf("\n\nRecord not found!!");
            next = prompt_not_found_action();
            if (next == 0)
                continue;
            return next == 1 ? 1 : 0;
        }
        if (account_is_fixed((AccountType)rec->type))
        {
            account_list_free(&list);
            storage_release_lock(lock_fd);
            audit_log_event(data_dir, "fixed_tx_blocked", (int64_t)target_acc, "blocked");
            printf("\n\nYou Cannot Deposit or Withdraw Cash on Fixed Accounts!\n");
            return 1;
        }

        printf("\n\nDo you want to\n1. Deposit\n2. Withdraw \n\nEnter Your Choice: ");
        if (read_int(&choice) != 0)
            choice = -1;
        if (choice == 1)
        {
            printf("Enter the Amount you want to Deposit (UGX): ");
            if (read_i64(&tx_amt) != 0 || !is_valid_amount(tx_amt))
            {
                printf("\nInvalid deposit amount. Transaction cancelled.\n");
            }
            else if (safe_add_i64(rec->balance, tx_amt, &updated_amt) != 0 || updated_amt > MAX_AMOUNT_UGX)
            {
                printf("\nDeposit amount exceeds allowed balance. Transaction cancelled.\n");
            }
            else
            {
                rec->balance = updated_amt;
                rec->last_tx_date = today_utc_date();
                modified = 1;
                if (storage_save_accounts(data_dir, &list) != 0)
                {
                    account_list_free(&list);
                    storage_release_lock(lock_fd);
                    printf("\nError updating record file. Original data was preserved.\n");
                    return 1;
                }
                audit_log_event(data_dir, "deposit", (int64_t)rec->acc_no, "ok");
                printf("\n\nDeposit successful.");
            }
        }
        else if (choice == 2)
        {
            printf("Enter the Amount you want to Withdraw (UGX): ");
            if (read_i64(&tx_amt) != 0 || !is_valid_amount(tx_amt))
            {
                printf("\nInvalid withdrawal amount. Transaction cancelled.\n");
            }
            else if (tx_amt > rec->balance || safe_sub_i64(rec->balance, tx_amt, &updated_amt) != 0)
            {
                audit_log_event(data_dir, "withdraw_denied", (int64_t)rec->acc_no, "insufficient_balance");
                printf("\nInsufficient balance. Withdrawal cancelled.\n");
            }
            else
            {
                rec->balance = updated_amt;
                rec->last_tx_date = today_utc_date();
                modified = 1;
                if (storage_save_accounts(data_dir, &list) != 0)
                {
                    account_list_free(&list);
                    storage_release_lock(lock_fd);
                    printf("\nError updating record file. Original data was preserved.\n");
                    return 1;
                }
                audit_log_event(data_dir, "withdraw", (int64_t)rec->acc_no, "ok");
                printf("\n\nWithdrawal successful.");
            }
        }
        else
        {
            printf("\nInvalid choice. No transaction made.\n");
        }
        (void)modified;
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

        printf("Do you want to check by\n1. Account No.\n2. Name\nEnter Your Choice: ");
        if (read_int(&choice) != 0)
            choice = -1;
        if (choice == 1)
        {
            printf("Enter the Account No.: ");
            if (read_u32(&target_acc) != 0)
            {
                account_list_free(&list);
                return 1;
            }
        }
        else if (choice == 2)
        {
            printf("Enter Name: ");
            if (read_text(target_name, sizeof(target_name)) != 0)
            {
                account_list_free(&list);
                return 1;
            }
        }

        if (choice == 1 || choice == 2)
        {
            ui_clear_screen();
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
            ui_clear_screen();
            printf("\nRecord not Found!\n");
            next = prompt_not_found_action();
            if (next == 0)
                continue;
            return next == 1 ? 1 : 0;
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

        printf("Enter the Account No. of the Client you want to Delete: ");
        if (read_u32(&target_acc) != 0)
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
            printf("\nRecord not Found!\n");
            next = prompt_not_found_action();
            if (next == 0)
                continue;
            return next == 1 ? 1 : 0;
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
            printf("\nRecord Deleted Successfully!\n");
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

    if (storage_load_accounts(data_dir, &list, &corrupt) != 0)
    {
        printf("\nRecord file header is invalid or unsupported.\n");
        return prompt_post_action();
    }
    ui_clear_screen();
    print_corrupt_warning(corrupt);
    if (list.count == 0)
    {
        printf("\nNo Records!\n");
    }
    else
    {
        printf("\nAccount No. \t\tName \t\tAddress \t\tPhone \n");
        for (size_t i = 0; i < list.count; i++)
        {
            const Account *rec = &list.items[i];
            printf("\n%6u\t\t %10s\t\t%10s\t\t%s", rec->acc_no, rec->name, rec->address, rec->phone);
        }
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
        ui_clear_screen();
        printf("\n\n\t KARUGUTU SAVINGS AND CREDIT COOPERATIVE SOCIETY");
        printf("\n\n\n\t\t Account Management System");
        printf("\n\n\n\t\t\t Main Menu");
        printf("\n\n\t\t1. Open New Account\n\t\t2. Update Info of Existing Account\n\t\t3. Make Transactions\n\t\t4. Details of Existing Account\n\t\t5. Delete Existing Account\n\t\t6. View Client List\n\t\t7. Change Password\n\t\t8. Exit\n\n\n\n\n\t\t Enter Your Choice: ");
        if (read_int(&choice) != 0)
        {
            if (feof(stdin))
                break;
            printf("\nInvalid choice. Please enter a number from 1 to 8.\n");
            continue;
        }

        ui_clear_screen();
        switch (choice)
        {
            case 1: running = handle_new_account(data_dir); break;
            case 2: running = handle_edit_account(data_dir); break;
            case 3: running = handle_transaction(data_dir); break;
            case 4: running = handle_view_account(data_dir); break;
            case 5: running = handle_delete_account(data_dir); break;
            case 6: running = handle_list_accounts(data_dir); break;
            case 7: running = handle_change_password(data_dir); break;
            case 8: running = 0; break;
            default:
                printf("\nInvalid choice. Please enter a number from 1 to 8.\n");
                break;
        }
    }
    printf("\n\n\t\tThank you for using Karugutu Sacco.\n\n");
    return 0;
}
