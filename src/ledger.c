#if !defined(_WIN32)
#define _POSIX_C_SOURCE 200809L
#endif

#include "ledger.h"

#include "auth_crypto.h"
#include "storage.h"
#include "validation.h"

#include <errno.h>
#include <fcntl.h>
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if !defined(_WIN32)
#include <sys/stat.h>
#include <unistd.h>
#endif

void ledger_list_init(LedgerList *list)
{
    list->items = NULL;
    list->count = 0;
    list->capacity = 0;
}

void ledger_list_free(LedgerList *list)
{
    if (list->items != NULL)
    {
        auth_secure_zero(list->items, list->capacity * sizeof(LedgerEntry));
        free(list->items);
    }
    list->items = NULL;
    list->count = 0;
    list->capacity = 0;
}

static int ledger_list_push(LedgerList *list, const LedgerEntry *entry)
{
    if (list->count == list->capacity)
    {
        size_t new_cap = (list->capacity == 0) ? 16 : list->capacity * 2;
        if (new_cap < list->capacity || new_cap > SIZE_MAX / sizeof(LedgerEntry))
            return -1;
        LedgerEntry *grown = (LedgerEntry *)realloc(list->items, new_cap * sizeof(LedgerEntry));
        if (grown == NULL)
            return -1;
        list->items = grown;
        list->capacity = new_cap;
    }
    list->items[list->count++] = *entry;
    return 0;
}

static void sanitize_note(const char *src, char *dst, size_t dst_size)
{
    size_t i = 0;
    if (src == NULL)
    {
        if (dst_size > 0)
            dst[0] = '\0';
        return;
    }
    for (; src[i] != '\0' && i + 1 < dst_size; i++)
    {
        unsigned char c = (unsigned char)src[i];
        dst[i] = (c < 0x20u || c == 0x7fu || c == '\t') ? ' ' : (char)c;
    }
    dst[i] = '\0';
}

int ledger_append(const char *data_dir, const LedgerEntry *entry)
{
    char path[512];
    char payload[256];
    char clean_note[LEDGER_NOTE_MAX];
    FILE *fp = NULL;
    int need_header = 0;
    int n;
    int ok = -1;

    if (storage_join_path(path, sizeof(path), data_dir, LEDGER_FILE_NAME) != 0)
        return -1;
    sanitize_note(entry->note, clean_note, sizeof(clean_note));
    n = snprintf(payload, sizeof(payload),
                 "%u\t%u/%u/%u\t%s\t%" PRId64 "\t%" PRId64 "\t%s",
                 entry->acc_no,
                 (unsigned)entry->date.month, (unsigned)entry->date.day, (unsigned)entry->date.year,
                 entry->type, entry->amount, entry->balance_after,
                 clean_note[0] != '\0' ? clean_note : "-");
    if (n < 0 || (size_t)n >= sizeof(payload))
        return -1;

#if defined(_WIN32)
    fp = fopen(path, "a+");
#else
    {
        int fd = open(path, O_RDWR | O_CREAT | O_APPEND, S_IRUSR | S_IWUSR);
        if (fd >= 0)
        {
            (void)fchmod(fd, S_IRUSR | S_IWUSR);
            fp = fdopen(fd, "a+");
            if (fp == NULL)
                close(fd);
        }
    }
#endif
    if (fp == NULL)
        return -1;

    if (fseek(fp, 0, SEEK_END) == 0 && ftell(fp) == 0)
        need_header = 1;
    if (need_header && fprintf(fp, "%s\n", LEDGER_HEADER) < 0)
    {
        (void)fclose(fp);
        return -1;
    }
    if (fprintf(fp, "%s\t%08x\n", payload, storage_crc32(payload, (size_t)n)) > 0 &&
        fflush(fp) == 0)
    {
#if !defined(_WIN32)
        (void)fsync(fileno(fp));
#endif
        ok = 0;
    }
    if (fclose(fp) != 0)
        ok = -1;
    return ok;
}

int ledger_load_for_account(const char *data_dir, uint32_t acc_no, LedgerList *out)
{
    char path[512];
    char line[384];
    FILE *fp;
    size_t len;

    ledger_list_init(out);
    if (storage_join_path(path, sizeof(path), data_dir, LEDGER_FILE_NAME) != 0)
        return -1;
    fp = fopen(path, "r");
    if (fp == NULL)
        return errno == ENOENT ? 0 : -1;

    if (fgets(line, (int)sizeof(line), fp) == NULL)
    {
        (void)fclose(fp);
        return 0;
    }
    len = strlen(line);
    while (len > 0 && (line[len - 1] == '\n' || line[len - 1] == '\r'))
        line[--len] = '\0';
    if (strcmp(line, LEDGER_HEADER) != 0)
    {
        (void)fclose(fp);
        return -1;
    }

    while (fgets(line, (int)sizeof(line), fp) != NULL)
    {
        char *last_tab;
        char *end = NULL;
        char *fields[6];
        unsigned long stored_crc;
        LedgerEntry entry;

        len = strlen(line);
        if (len > 0 && line[len - 1] == '\n')
        {
            line[--len] = '\0';
        }
        else if (!feof(fp))
        {
            int ch;
            while ((ch = fgetc(fp)) != '\n' && ch != EOF)
            {
            }
            continue;
        }
        while (len > 0 && line[len - 1] == '\r')
            line[--len] = '\0';
        if (len == 0)
            continue;

        last_tab = strrchr(line, '\t');
        if (last_tab == NULL || strlen(last_tab + 1) != 8)
            continue;
        errno = 0;
        stored_crc = strtoul(last_tab + 1, &end, 16);
        if (errno != 0 || end == last_tab + 1 || *end != '\0')
            continue;
        if ((uint32_t)stored_crc != storage_crc32(line, (size_t)(last_tab - line)))
            continue;
        *last_tab = '\0';

        char *cursor = line;
        int valid_cols = 1;
        for (int i = 0; i < 6; i++)
        {
            fields[i] = cursor;
            if (i < 5)
            {
                char *sep = strchr(cursor, '\t');
                if (sep == NULL)
                {
                    valid_cols = 0;
                    break;
                }
                *sep = '\0';
                cursor = sep + 1;
            }
        }
        if (!valid_cols)
            continue;

        memset(&entry, 0, sizeof(entry));
        if (parse_u32_exact(fields[0], &entry.acc_no) != 0)
            continue;
        if (entry.acc_no != acc_no)
            continue;
        if (parse_date_str(fields[1], &entry.date) != 0)
            continue;
        if (strlen(fields[2]) >= sizeof(entry.type))
            continue;
        strncpy(entry.type, fields[2], sizeof(entry.type) - 1);
        if (parse_i64_exact(fields[3], &entry.amount) != 0 ||
            parse_i64_exact(fields[4], &entry.balance_after) != 0)
            continue;
        if (strlen(fields[5]) >= sizeof(entry.note))
            continue;
        strncpy(entry.note, fields[5], sizeof(entry.note) - 1);
        if (ledger_list_push(out, &entry) != 0)
        {
            (void)fclose(fp);
            ledger_list_free(out);
            return -1;
        }
    }

    (void)fclose(fp);
    return 0;
}
