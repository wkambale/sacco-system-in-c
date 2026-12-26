#include "account.h"

#include "auth_crypto.h"
#include "validation.h"

#include <stdlib.h>
#include <string.h>

const char *account_type_name(AccountType type)
{
    switch (type)
    {
        case ACC_SAVING:  return "Saving";
        case ACC_CURRENT: return "Current";
        case ACC_FIXED1:  return "Fixed1";
        case ACC_FIXED2:  return "Fixed2";
        case ACC_FIXED3:  return "Fixed3";
        default:          return NULL;
    }
}

AccountType account_type_from_name(const char *name)
{
    if (name == NULL)
        return ACC_INVALID;
    if (str_casecmp(name, "Saving") == 0)
        return ACC_SAVING;
    if (str_casecmp(name, "Current") == 0)
        return ACC_CURRENT;
    if (str_casecmp(name, "Fixed1") == 0)
        return ACC_FIXED1;
    if (str_casecmp(name, "Fixed2") == 0)
        return ACC_FIXED2;
    if (str_casecmp(name, "Fixed3") == 0)
        return ACC_FIXED3;
    return ACC_INVALID;
}

int account_is_fixed(AccountType type)
{
    return type == ACC_FIXED1 || type == ACC_FIXED2 || type == ACC_FIXED3;
}

const char *account_status_name(AccountStatus status)
{
    return status == ACC_STATUS_CLOSED ? "closed" : "active";
}

AccountStatus account_status_from_name(const char *name)
{
    if (name != NULL && str_casecmp(name, "closed") == 0)
        return ACC_STATUS_CLOSED;
    return ACC_STATUS_ACTIVE;
}

void account_list_init(AccountList *list)
{
    list->items = NULL;
    list->count = 0;
    list->capacity = 0;
}

void account_list_free(AccountList *list)
{
    if (list->items != NULL)
    {
        auth_secure_zero(list->items, list->capacity * sizeof(Account));
        free(list->items);
    }
    list->items = NULL;
    list->count = 0;
    list->capacity = 0;
}

int account_list_push(AccountList *list, const Account *account)
{
    if (list->count == list->capacity)
    {
        size_t new_cap = (list->capacity == 0) ? 16 : list->capacity * 2;
        if (new_cap < list->capacity || new_cap > SIZE_MAX / sizeof(Account))
            return -1;
        Account *grown = (Account *)realloc(list->items, new_cap * sizeof(Account));
        if (grown == NULL)
            return -1;
        if (new_cap > list->capacity)
            memset(grown + list->capacity, 0, (new_cap - list->capacity) * sizeof(Account));
        list->items = grown;
        list->capacity = new_cap;
    }
    list->items[list->count++] = *account;
    return 0;
}

Account *account_list_find_mut(AccountList *list, uint32_t acc_no)
{
    for (size_t i = 0; i < list->count; i++)
    {
        if (list->items[i].acc_no == acc_no)
            return &list->items[i];
    }
    return NULL;
}

const Account *account_list_find(const AccountList *list, uint32_t acc_no)
{
    for (size_t i = 0; i < list->count; i++)
    {
        if (list->items[i].acc_no == acc_no)
            return &list->items[i];
    }
    return NULL;
}

int account_list_remove_at(AccountList *list, size_t index)
{
    if (index >= list->count)
        return -1;
    if (index + 1 < list->count)
    {
        memmove(&list->items[index], &list->items[index + 1],
                (list->count - index - 1) * sizeof(Account));
    }
    list->count--;
    auth_secure_zero(&list->items[list->count], sizeof(Account));
    return 0;
}

uint32_t account_list_next_id(const AccountList *list)
{
    uint32_t max_id = 1000u;
    for (size_t i = 0; i < list->count; i++)
    {
        if (list->items[i].acc_no > max_id)
            max_id = list->items[i].acc_no;
    }
    return max_id + 1u;
}
