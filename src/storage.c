#if !defined(_WIN32)
#define _POSIX_C_SOURCE 200809L
#endif

#include "storage.h"

#include "auth_crypto.h"
#include "validation.h"

#include <errno.h>
#include <fcntl.h>
#include <inttypes.h>
#include <stdlib.h>
#include <string.h>

#if defined(_WIN32)
#include <io.h>
#include <windows.h>
#else
#include <sys/stat.h>
#include <unistd.h>
#endif

int storage_join_path(char *out, size_t size, const char *dir, const char *name)
{
    size_t dlen;
    int n;
    if (dir == NULL || dir[0] == '\0' || strcmp(dir, ".") == 0)
        n = snprintf(out, size, "%s", name);
    else
    {
        dlen = strlen(dir);
        if (dir[dlen - 1] == '/' || dir[dlen - 1] == '\\')
            n = snprintf(out, size, "%s%s", dir, name);
        else
            n = snprintf(out, size, "%s/%s", dir, name);
    }
    return (n >= 0 && (size_t)n < size) ? 0 : -1;
}

uint32_t storage_crc32(const char *data, size_t len)
{
    uint32_t crc = 0xffffffffu;
    for (size_t i = 0; i < len; i++)
    {
        crc ^= (uint8_t)data[i];
        for (int b = 0; b < 8; b++)
        {
            if (crc & 1u)
                crc = (crc >> 1) ^ 0xedb88320u;
            else
                crc >>= 1;
        }
    }
    return ~crc;
}

int storage_acquire_lock(const char *data_dir)
{
    char path[512];
    if (storage_join_path(path, sizeof(path), data_dir, LOCK_FILE_NAME) != 0)
        return -1;
#if defined(_WIN32)
    HANDLE h = CreateFileA(path, GENERIC_READ | GENERIC_WRITE,
                           FILE_SHARE_READ | FILE_SHARE_WRITE, NULL,
                           OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h == INVALID_HANDLE_VALUE)
        return -1;
    OVERLAPPED ov;
    memset(&ov, 0, sizeof(ov));
    if (!LockFileEx(h, LOCKFILE_EXCLUSIVE_LOCK, 0, 1, 0, &ov))
    {
        CloseHandle(h);
        return -1;
    }
    return _open_osfhandle((intptr_t)h, _O_RDWR);
#else
    int fd = open(path, O_RDWR | O_CREAT, S_IRUSR | S_IWUSR);
    struct flock fl;
    if (fd < 0)
        return -1;
    (void)fchmod(fd, S_IRUSR | S_IWUSR);
    memset(&fl, 0, sizeof(fl));
    fl.l_type = F_WRLCK;
    fl.l_whence = SEEK_SET;
    fl.l_start = 0;
    fl.l_len = 0;
    while (fcntl(fd, F_SETLKW, &fl) < 0)
    {
        if (errno != EINTR)
        {
            close(fd);
            return -1;
        }
    }
    return fd;
#endif
}

void storage_release_lock(int fd)
{
    if (fd >= 0)
    {
#if defined(_WIN32)
        _close(fd);
#else
        close(fd);
#endif
    }
}

FILE *storage_open_temp(const char *data_dir, const char *prefix, char *tmp_path, size_t path_size)
{
    char template_name[64];
    int n = snprintf(template_name, sizeof(template_name), "%s.XXXXXX", prefix);
    if (n < 0 || (size_t)n >= sizeof(template_name))
        return NULL;
    if (storage_join_path(tmp_path, path_size, data_dir, template_name) != 0)
        return NULL;
#if defined(_WIN32)
    if (_mktemp_s(tmp_path, path_size) != 0)
        return NULL;
    int fd = _open(tmp_path, _O_WRONLY | _O_CREAT | _O_EXCL | _O_BINARY, _S_IREAD | _S_IWRITE);
    if (fd < 0)
        return NULL;
    FILE *fp = _fdopen(fd, "wb");
    if (fp == NULL)
    {
        _close(fd);
        remove(tmp_path);
    }
    return fp;
#else
    int fd = mkstemp(tmp_path);
    if (fd < 0)
        return NULL;
    (void)fchmod(fd, S_IRUSR | S_IWUSR);
    FILE *fp = fdopen(fd, "w");
    if (fp == NULL)
    {
        close(fd);
        (void)unlink(tmp_path);
    }
    return fp;
#endif
}

void storage_abort_temp(FILE *fp, const char *tmp_path)
{
    if (fp != NULL)
        (void)fclose(fp);
    if (tmp_path != NULL && tmp_path[0] != '\0')
    {
#if defined(_WIN32)
        remove(tmp_path);
#else
        (void)unlink(tmp_path);
#endif
    }
}

int storage_commit_temp(FILE *fp, const char *tmp_path, const char *target_path)
{
    int fd;
    if (fp == NULL)
        return -1;
    if (ferror(fp) || fflush(fp) != 0)
    {
        storage_abort_temp(fp, tmp_path);
        return -1;
    }
#if defined(_WIN32)
    fd = _fileno(fp);
    if (fd < 0 || _commit(fd) != 0)
    {
        storage_abort_temp(fp, tmp_path);
        return -1;
    }
    if (fclose(fp) != 0)
    {
        remove(tmp_path);
        return -1;
    }
    if (!MoveFileExA(tmp_path, target_path, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
    {
        remove(tmp_path);
        return -1;
    }
    return 0;
#else
    fd = fileno(fp);
    if (fd < 0 || fsync(fd) != 0)
    {
        storage_abort_temp(fp, tmp_path);
        return -1;
    }
    if (fclose(fp) != 0)
    {
        (void)unlink(tmp_path);
        return -1;
    }
    if (rename(tmp_path, target_path) != 0)
    {
        (void)unlink(tmp_path);
        return -1;
    }
    return 0;
#endif
}

static int write_record_line(FILE *fp, const Account *rec)
{
    const char *type_str = account_type_name((AccountType)rec->type);
    char payload[512];
    int n;
    if (type_str == NULL)
        return -1;
    n = snprintf(payload, sizeof(payload),
                 "%u\t%s\t%u/%u/%u\t%u\t%s\t%s\t%s\t%s\t%" PRId64 "\t%u/%u/%u\t%u/%u/%u\t%s",
                 rec->acc_no, rec->name,
                 (unsigned)rec->dob.month, (unsigned)rec->dob.day, (unsigned)rec->dob.year,
                 (unsigned)rec->age, rec->address, rec->citizenship,
                 rec->phone, type_str, rec->balance,
                 (unsigned)rec->deposit_date.month, (unsigned)rec->deposit_date.day, (unsigned)rec->deposit_date.year,
                 (unsigned)rec->last_tx_date.month, (unsigned)rec->last_tx_date.day, (unsigned)rec->last_tx_date.year,
                 account_status_name((AccountStatus)rec->status));
    if (n < 0 || (size_t)n >= sizeof(payload))
        return -1;
    return fprintf(fp, "%s\t%08x\n", payload, storage_crc32(payload, (size_t)n)) > 0 ? 0 : -1;
}

static int read_record_line(FILE *fp, Account *rec, int version)
{
    char line[640];
    size_t len;
    int expected_cols = (version >= 2) ? 12 : 11;

    while (fgets(line, (int)sizeof(line), fp) != NULL)
    {
        char *last_tab;
        char *end = NULL;
        char *fields[12];
        unsigned long stored_crc;
        int age_val = 0;
        AccountType type_val;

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
            return -1;
        }
        while (len > 0 && line[len - 1] == '\r')
            line[--len] = '\0';
        if (len == 0)
            continue;

        last_tab = strrchr(line, '\t');
        if (last_tab == NULL || strlen(last_tab + 1) != 8)
            return -1;
        errno = 0;
        stored_crc = strtoul(last_tab + 1, &end, 16);
        if (errno != 0 || end == last_tab + 1 || *end != '\0')
            return -1;
        if ((uint32_t)stored_crc != storage_crc32(line, (size_t)(last_tab - line)))
            return -1;
        *last_tab = '\0';

        char *cursor = line;
        for (int i = 0; i < expected_cols; i++)
        {
            fields[i] = cursor;
            if (i < expected_cols - 1)
            {
                char *sep = strchr(cursor, '\t');
                if (sep == NULL)
                    return -1;
                *sep = '\0';
                cursor = sep + 1;
            }
            else if (strchr(cursor, '\t') != NULL)
            {
                return -1;
            }
        }

        memset(rec, 0, sizeof(*rec));
        if (parse_u32_exact(fields[0], &rec->acc_no) != 0 || rec->acc_no == 0)
            return -1;
        if (fields[1][0] == '\0' || strlen(fields[1]) >= sizeof(rec->name))
            return -1;
        strncpy(rec->name, fields[1], sizeof(rec->name) - 1);
        if (parse_date_str(fields[2], &rec->dob) != 0)
            return -1;
        if (parse_int_exact(fields[3], &age_val) != 0 || age_val < 0 || age_val > 130)
            return -1;
        rec->age = (uint8_t)age_val;
        if (fields[4][0] == '\0' || strlen(fields[4]) >= sizeof(rec->address))
            return -1;
        strncpy(rec->address, fields[4], sizeof(rec->address) - 1);
        if (fields[5][0] == '\0' || strlen(fields[5]) >= sizeof(rec->citizenship))
            return -1;
        strncpy(rec->citizenship, fields[5], sizeof(rec->citizenship) - 1);
        if (fields[6][0] == '\0' || strlen(fields[6]) >= sizeof(rec->phone))
            return -1;
        strncpy(rec->phone, fields[6], sizeof(rec->phone) - 1);
        type_val = account_type_from_name(fields[7]);
        if (type_val == ACC_INVALID)
            return -1;
        rec->type = (uint8_t)type_val;
        rec->status = (version >= 2) ? (uint8_t)account_status_from_name(fields[11]) : (uint8_t)ACC_STATUS_ACTIVE;
        if (version >= 2 && strcmp(fields[11], "active") != 0 && strcmp(fields[11], "closed") != 0)
            return -1;
        if (parse_i64_exact(fields[8], &rec->balance) != 0 || rec->balance < 0)
            return -1;
        if (parse_date_str(fields[9], &rec->deposit_date) != 0)
            return -1;
        if (parse_date_str(fields[10], &rec->last_tx_date) != 0)
            return -1;
        return 1;
    }
    return 0;
}

int storage_load_accounts(const char *data_dir, AccountList *list, size_t *corrupt_count)
{
    char path[512];
    char line[128];
    FILE *fp;
    Account rec;
    size_t len;
    int rc;

    account_list_init(list);
    if (corrupt_count != NULL)
        *corrupt_count = 0;

    if (storage_join_path(path, sizeof(path), data_dir, RECORD_FILE_NAME) != 0)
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
    if (len > 0 && line[len - 1] == '\n')
        line[--len] = '\0';
    else if (!feof(fp))
    {
        (void)fclose(fp);
        return -1;
    }
    while (len > 0 && line[len - 1] == '\r')
        line[--len] = '\0';
    int version = 0;
    if (strcmp(line, RECORD_HEADER) == 0)
        version = 2;
    else if (strcmp(line, RECORD_HEADER_V1) == 0)
        version = 1;
    else
    {
        (void)fclose(fp);
        return -1;
    }

    while ((rc = read_record_line(fp, &rec, version)) != 0)
    {
        if (rc < 0)
        {
            if (corrupt_count != NULL)
                (*corrupt_count)++;
            continue;
        }
        if (account_list_push(list, &rec) != 0)
        {
            auth_secure_zero(&rec, sizeof(rec));
            (void)fclose(fp);
            account_list_free(list);
            return -1;
        }
    }
    auth_secure_zero(&rec, sizeof(rec));
    (void)fclose(fp);
    return 0;
}

int storage_save_accounts(const char *data_dir, const AccountList *list)
{
    char path[512];
    char tmp_path[512];
    FILE *fp;

    if (storage_join_path(path, sizeof(path), data_dir, RECORD_FILE_NAME) != 0)
        return -1;
    fp = storage_open_temp(data_dir, "record.tmp", tmp_path, sizeof(tmp_path));
    if (fp == NULL)
        return -1;
    if (fprintf(fp, "%s\n", RECORD_HEADER) < 0)
    {
        storage_abort_temp(fp, tmp_path);
        return -1;
    }
    for (size_t i = 0; i < list->count; i++)
    {
        if (write_record_line(fp, &list->items[i]) != 0)
        {
            storage_abort_temp(fp, tmp_path);
            return -1;
        }
    }
    return storage_commit_temp(fp, tmp_path, path);
}

static int write_csv_cell(FILE *fp, const char *s, int guard_formula)
{
    if (fputc('"', fp) == EOF)
        return -1;
    if (guard_formula && s[0] != '\0' &&
        (s[0] == '=' || s[0] == '+' || s[0] == '-' || s[0] == '@' || s[0] == '\t' || s[0] == '\r'))
    {
        if (fputc('\'', fp) == EOF)
            return -1;
    }
    for (const char *p = s; *p != '\0'; p++)
    {
        if (*p == '"' && fputc('"', fp) == EOF)
            return -1;
        if (fputc(*p, fp) == EOF)
            return -1;
    }
    return fputc('"', fp) == EOF ? -1 : 0;
}

int storage_export_csv(const char *data_dir, const AccountList *list, char *out_path, size_t out_size)
{
    char tmp_path[512];
    FILE *fp;
    if (storage_join_path(out_path, out_size, data_dir, EXPORT_FILE_NAME) != 0)
        return -1;
    fp = storage_open_temp(data_dir, "export.tmp", tmp_path, sizeof(tmp_path));
    if (fp == NULL)
        return -1;
    if (fprintf(fp, "account_no,name,dob,age,address,citizenship,phone,type,status,balance_ugx,deposit_date,last_tx_date\n") < 0)
    {
        storage_abort_temp(fp, tmp_path);
        return -1;
    }
    for (size_t i = 0; i < list->count; i++)
    {
        const Account *r = &list->items[i];
        const char *type_str = account_type_name((AccountType)r->type);
        const char *status_str = account_status_name((AccountStatus)r->status);
        if (fprintf(fp, "%u,", r->acc_no) < 0 ||
            write_csv_cell(fp, r->name, 1) != 0 ||
            fprintf(fp, ",%04u-%02u-%02u,%u,", (unsigned)r->dob.year, (unsigned)r->dob.month, (unsigned)r->dob.day, (unsigned)r->age) < 0 ||
            write_csv_cell(fp, r->address, 1) != 0 ||
            fputc(',', fp) == EOF ||
            write_csv_cell(fp, r->citizenship, 1) != 0 ||
            fputc(',', fp) == EOF ||
            write_csv_cell(fp, r->phone, 1) != 0 ||
            fprintf(fp, ",%s,%s,%" PRId64 ",%04u-%02u-%02u,%04u-%02u-%02u\n",
                    type_str != NULL ? type_str : "unknown",
                    status_str,
                    r->balance,
                    (unsigned)r->deposit_date.year, (unsigned)r->deposit_date.month, (unsigned)r->deposit_date.day,
                    (unsigned)r->last_tx_date.year, (unsigned)r->last_tx_date.month, (unsigned)r->last_tx_date.day) < 0)
        {
            storage_abort_temp(fp, tmp_path);
            return -1;
        }
    }
    return storage_commit_temp(fp, tmp_path, out_path);
}
