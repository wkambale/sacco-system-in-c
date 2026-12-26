#ifndef ACCOUNT_H
#define ACCOUNT_H

#include <stddef.h>
#include <stdint.h>

#define ACCOUNT_NAME_MAX 60
#define ACCOUNT_ADDRESS_MAX 60
#define ACCOUNT_CITIZENSHIP_MAX 32
#define ACCOUNT_PHONE_MAX 24

typedef enum
{
    ACC_INVALID = 0,
    ACC_SAVING = 1,
    ACC_CURRENT = 2,
    ACC_FIXED1 = 3,
    ACC_FIXED2 = 4,
    ACC_FIXED3 = 5
} AccountType;

typedef enum
{
    ACC_STATUS_ACTIVE = 0,
    ACC_STATUS_CLOSED = 1
} AccountStatus;

/* Compact 4-byte calendar date */
typedef struct
{
    uint16_t year;
    uint8_t month;
    uint8_t day;
} Date;

/* Ordered from largest alignment to smallest to minimize struct padding */
typedef struct
{
    int64_t balance;
    uint32_t acc_no;
    Date dob;
    Date deposit_date;
    Date last_tx_date;
    uint8_t age;
    uint8_t type;
    uint8_t status;
    char name[ACCOUNT_NAME_MAX];
    char address[ACCOUNT_ADDRESS_MAX];
    char citizenship[ACCOUNT_CITIZENSHIP_MAX];
    char phone[ACCOUNT_PHONE_MAX];
} Account;

typedef struct
{
    Account *items;
    size_t count;
    size_t capacity;
} AccountList;

const char *account_type_name(AccountType type);
AccountType account_type_from_name(const char *name);
int account_is_fixed(AccountType type);
const char *account_status_name(AccountStatus status);
AccountStatus account_status_from_name(const char *name);

void account_list_init(AccountList *list);
void account_list_free(AccountList *list);
int account_list_push(AccountList *list, const Account *account);
Account *account_list_find_mut(AccountList *list, uint32_t acc_no);
const Account *account_list_find(const AccountList *list, uint32_t acc_no);
int account_list_remove_at(AccountList *list, size_t index);
uint32_t account_list_next_id(const AccountList *list);

#endif
