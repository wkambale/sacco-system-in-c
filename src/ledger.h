#ifndef LEDGER_H
#define LEDGER_H

#include "account.h"

#include <stddef.h>
#include <stdint.h>

#define LEDGER_FILE_NAME "transactions.tsv"
#define LEDGER_HEADER "sacco_ledger_v1"
#define LEDGER_TYPE_MAX 16
#define LEDGER_NOTE_MAX 64

typedef struct
{
    int64_t amount;
    int64_t balance_after;
    uint32_t acc_no;
    Date date;
    char type[LEDGER_TYPE_MAX];
    char note[LEDGER_NOTE_MAX];
} LedgerEntry;

typedef struct
{
    LedgerEntry *items;
    size_t count;
    size_t capacity;
} LedgerList;

void ledger_list_init(LedgerList *list);
void ledger_list_free(LedgerList *list);
int ledger_append(const char *data_dir, const LedgerEntry *entry);
int ledger_load_for_account(const char *data_dir, uint32_t acc_no, LedgerList *out);

#endif
