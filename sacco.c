#if !defined(_WIN32)
#define _POSIX_C_SOURCE 200809L
#endif

#include "auth_crypto.h"

#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <inttypes.h>
#include <limits.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#if defined(_WIN32)
#include <io.h>
#include <windows.h>
#else
#include <termios.h>
#include <time.h>
#include <unistd.h>
#endif

#define PASSWORD_FILE "password.dat"
#define RECORD_FILE "record.dat"
#define LOCK_FILE "sacco.lock"
#define AUDIT_LOG_FILE "audit.log"
#define MAX_AMOUNT_UGX 1000000000000LL
#define RECORD_HEADER "sacco_db_v1"
#define MIN_PASSWORD_LEN 8
#define MAX_PASSWORD_LEN 127
#define MAX_LOGIN_ATTEMPTS 3
#define MIN_AUTH_ITERATIONS 10000u
#define MAX_AUTH_ITERATIONS 5000000u
//Used to exit the banking system
int main_exit;
//Structures that hold all the variables needed in the program
struct date
{
    int month, day, year;

};

typedef struct AccountRecord
{
    char name[60];
    char address[60];
    char citizenship[32];
    char phone[24];
    char acc_type[10];
    int64_t amt;
    int acc_no;
    int age;
    struct date dob;
    struct date deposit;
    struct date last_tx;
} AccountRecord;

static AccountRecord add, upd, check, rem, transaction;

// Checked 64-bit integer arithmetic helpers for monetary values in Ugx
static int safe_add_i64(int64_t a, int64_t b, int64_t *out)
{
    if ((b > 0 && a > INT64_MAX - b) || (b < 0 && a < INT64_MIN - b))
        return -1;
    *out = a + b;
    return 0;
}

static int safe_sub_i64(int64_t a, int64_t b, int64_t *out)
{
    if ((b > 0 && a < INT64_MIN + b) || (b < 0 && a > INT64_MAX + b))
        return -1;
    *out = a - b;
    return 0;
}

// Compute simple interest in integer Ugx rounded to nearest shilling
static int64_t interest_ugx(int64_t principal, int rate_percent, int months)
{
    int64_t factor;
    if (principal <= 0 || rate_percent <= 0 || months <= 0)
        return 0;
    factor = (int64_t)rate_percent * (int64_t)months;
    if (principal > (INT64_MAX - 600) / factor)
        return 0;
    return (principal * factor + 600) / 1200;
}
// Forward declarations
static void clear_screen(void);
static int str_casecmp(const char *a, const char *b);
static void exit_app(void);
static void wipe_record_buffers(void);
void menu(void);
static int prompt_post_action(void);
static int prompt_not_found_action(void);
static int new_acc(void);
static int edit(void);
static int transact(void);
static int see(void);
static int erase(void);
static int view_list(void);
static int change_password(void);
static int setup_password(void);
static int verify_password(const char *password);
static int save_password_hash(const char *password);
static int read_password(const char *prompt, char *buf, size_t size);
static void delay_after_failure(void);

// Clear screen using Ansi escape sequence when stdout is an interactive terminal
static void clear_screen(void)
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

// Portable case-insensitive string comparison
static int str_casecmp(const char *a, const char *b)
{
    while (*a != '\0' && *b != '\0')
    {
        int ca = tolower((unsigned char)*a);
        int cb = tolower((unsigned char)*b);
        if (ca != cb)
            return ca - cb;
        a++;
        b++;
    }
    return tolower((unsigned char)*a) - tolower((unsigned char)*b);
}

// Exit application cleanly
static void exit_app(void)
{
    wipe_record_buffers();
    printf("\n\n\t\tThank you for using Karugutu Sacco.\n\n");
    exit(0);
}

// Consume remaining characters on the current input line
static void discard_line(void)
{
    int ch;
    while ((ch = getchar()) != '\n' && ch != EOF)
    {
    }
}

// Read a bounded line from stdin; returns 0 on success, -1 on end of file, -2 on overflow
static int read_line(char *buf, size_t size)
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
    {
        buf[--len] = '\0';
    }
    return 0;
}

// Read a bounded single-token string with no internal whitespace
static int read_token(char *buf, size_t size)
{
    char *start;
    char *end;
    int rc = read_line(buf, size);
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

// Read and strictly parse a signed int from a line
static int read_int(int *out)
{
    char buf[64];
    char *end = NULL;
    long val;
    if (read_line(buf, sizeof(buf)) != 0)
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

// Read and strictly parse a signed 64-bit integer from a line
static int read_i64(int64_t *out)
{
    char buf[64];
    char *end = NULL;
    long long val;
    if (read_line(buf, sizeof(buf)) != 0)
        return -1;
    errno = 0;
    val = strtoll(buf, &end, 10);
    if (errno != 0 || end == buf)
        return -1;
    while (*end != '\0' && isspace((unsigned char)*end))
        end++;
    if (*end != '\0' || val < INT64_MIN || val > INT64_MAX)
        return -1;
    *out = (int64_t)val;
    return 0;
}

// Read and parse a m/d/y date strictly from a bounded line
static int read_date(int *month, int *day, int *year)
{
    char buf[64];
    char *p;
    char *end = NULL;
    long parts[3];
    if (read_line(buf, sizeof(buf)) != 0)
        return -1;
    p = buf;
    for (int idx = 0; idx < 3; idx++)
    {
        errno = 0;
        parts[idx] = strtol(p, &end, 10);
        if (errno != 0 || end == p || parts[idx] < INT_MIN || parts[idx] > INT_MAX)
            return -1;
        p = end;
        if (idx < 2)
        {
            if (*p != '/')
                return -1;
            p++;
        }
    }
    while (*p != '\0' && isspace((unsigned char)*p))
        p++;
    if (*p != '\0')
        return -1;
    *month = (int)parts[0];
    *day = (int)parts[1];
    *year = (int)parts[2];
    return 0;
}

// Read bounded text allowing internal spaces while rejecting control characters
static int read_text(char *buf, size_t size)
{
    char *start;
    char *end;
    int rc = read_line(buf, size);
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

static struct date today_utc_date(void)
{
    time_t now = time(NULL);
    struct tm utc_tm;
    struct date d = {1, 1, 2025};
#if defined(_WIN32)
    if (gmtime_s(&utc_tm, &now) == 0)
#else
    if (gmtime_r(&now, &utc_tm) != NULL)
#endif
    {
        d.month = utc_tm.tm_mon + 1;
        d.day = utc_tm.tm_mday;
        d.year = utc_tm.tm_year + 1900;
    }
    return d;
}

static uint32_t crc32_compute(const char *data, size_t len)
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

static int parse_date_str(const char *s, struct date *out)
{
    char *end = NULL;
    long parts[3];
    const char *p = s;
    for (int i = 0; i < 3; i++)
    {
        errno = 0;
        parts[i] = strtol(p, &end, 10);
        if (errno != 0 || end == p || parts[i] < INT_MIN || parts[i] > INT_MAX)
            return -1;
        p = end;
        if (i < 2)
        {
            if (*p != '/')
                return -1;
            p++;
        }
    }
    if (*p != '\0')
        return -1;
    out->month = (int)parts[0];
    out->day = (int)parts[1];
    out->year = (int)parts[2];
    return 0;
}

static int parse_int_exact(const char *s, int *out)
{
    char *end = NULL;
    long v;
    errno = 0;
    v = strtol(s, &end, 10);
    if (errno != 0 || end == s || *end != '\0' || v < INT_MIN || v > INT_MAX)
        return -1;
    *out = (int)v;
    return 0;
}

static int parse_i64_exact(const char *s, int64_t *out)
{
    char *end = NULL;
    long long v;
    errno = 0;
    v = strtoll(s, &end, 10);
    if (errno != 0 || end == s || *end != '\0' || v < INT64_MIN || v > INT64_MAX)
        return -1;
    *out = (int64_t)v;
    return 0;
}

static int write_record_header(FILE *fp)
{
    return fprintf(fp, "%s\n", RECORD_HEADER) > 0 ? 0 : -1;
}

// Returns 0 if valid header consumed, 1 if file is empty, -1 if header invalid
static int read_record_header(FILE *fp)
{
    char line[128];
    size_t len;
    if (fgets(line, (int)sizeof(line), fp) == NULL)
        return 1;
    len = strlen(line);
    if (len > 0 && line[len - 1] == '\n')
        line[--len] = '\0';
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
    return strcmp(line, RECORD_HEADER) == 0 ? 0 : -1;
}

static int write_record_line(FILE *fp, const AccountRecord *rec)
{
    char payload[512];
    int n = snprintf(payload, sizeof(payload),
                     "%d\t%s\t%d/%d/%d\t%d\t%s\t%s\t%s\t%s\t%" PRId64 "\t%d/%d/%d\t%d/%d/%d",
                     rec->acc_no, rec->name,
                     rec->dob.month, rec->dob.day, rec->dob.year,
                     rec->age, rec->address, rec->citizenship,
                     rec->phone, rec->acc_type, rec->amt,
                     rec->deposit.month, rec->deposit.day, rec->deposit.year,
                     rec->last_tx.month, rec->last_tx.day, rec->last_tx.year);
    if (n < 0 || (size_t)n >= sizeof(payload))
        return -1;
    uint32_t crc = crc32_compute(payload, (size_t)n);
    return fprintf(fp, "%s\t%08x\n", payload, crc) > 0 ? 0 : -1;
}

// Returns 1 on parsed record, 0 on end of file, -1 on corrupt line
static int read_record_line(FILE *fp, AccountRecord *rec)
{
    char line[640];
    char *last_tab;
    char *end = NULL;
    char *fields[11];
    unsigned long stored_crc;
    uint32_t calc_crc;
    size_t len;

    while (fgets(line, (int)sizeof(line), fp) != NULL)
    {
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
        calc_crc = crc32_compute(line, (size_t)(last_tab - line));
        if ((uint32_t)stored_crc != calc_crc)
            return -1;
        *last_tab = '\0';

        char *cursor = line;
        for (int i = 0; i < 11; i++)
        {
            fields[i] = cursor;
            if (i < 10)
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
        if (parse_int_exact(fields[0], &rec->acc_no) != 0 || rec->acc_no <= 0)
            return -1;
        if (fields[1][0] == '\0' || strlen(fields[1]) >= sizeof(rec->name))
            return -1;
        strncpy(rec->name, fields[1], sizeof(rec->name) - 1);
        if (parse_date_str(fields[2], &rec->dob) != 0)
            return -1;
        if (parse_int_exact(fields[3], &rec->age) != 0 || rec->age < 0 || rec->age > 130)
            return -1;
        if (fields[4][0] == '\0' || strlen(fields[4]) >= sizeof(rec->address))
            return -1;
        strncpy(rec->address, fields[4], sizeof(rec->address) - 1);
        if (fields[5][0] == '\0' || strlen(fields[5]) >= sizeof(rec->citizenship))
            return -1;
        strncpy(rec->citizenship, fields[5], sizeof(rec->citizenship) - 1);
        if (fields[6][0] == '\0' || strlen(fields[6]) >= sizeof(rec->phone))
            return -1;
        strncpy(rec->phone, fields[6], sizeof(rec->phone) - 1);
        if (fields[7][0] == '\0' || strlen(fields[7]) >= sizeof(rec->acc_type))
            return -1;
        strncpy(rec->acc_type, fields[7], sizeof(rec->acc_type) - 1);
        if (parse_i64_exact(fields[8], &rec->amt) != 0 || rec->amt < 0)
            return -1;
        if (parse_date_str(fields[9], &rec->deposit) != 0)
            return -1;
        if (parse_date_str(fields[10], &rec->last_tx) != 0)
            return -1;
        return 1;
    }
    return 0;
}

// Acquire an exclusive advisory lock for file updates; returns lock fd or -1
static int acquire_lock(void)
{
#if defined(_WIN32)
    HANDLE h = CreateFileA(LOCK_FILE, GENERIC_READ | GENERIC_WRITE,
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
    int fd = open(LOCK_FILE, O_RDWR | O_CREAT, S_IRUSR | S_IWUSR);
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

// Release an advisory lock obtained from acquire_lock
static void release_lock(int fd)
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

// Open a unique temporary file in the current directory with owner-only permissions
static FILE *open_temp_file(const char *prefix, char *tmp_path, size_t path_size)
{
    int n = snprintf(tmp_path, path_size, "%s.XXXXXX", prefix);
    if (n < 0 || (size_t)n >= path_size)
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
        unlink(tmp_path);
    }
    return fp;
#endif
}

// Close and delete a temporary file on abort
static void abort_temp_file(FILE *fp, const char *tmp_path)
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

// Flush, sync, close, and atomically replace target_path with tmp_path
static int commit_temp_file(FILE *fp, const char *tmp_path, const char *target_path)
{
    int fd;
    if (fp == NULL)
        return -1;
    if (ferror(fp) || fflush(fp) != 0)
    {
        abort_temp_file(fp, tmp_path);
        return -1;
    }
#if defined(_WIN32)
    fd = _fileno(fp);
    if (fd < 0 || _commit(fd) != 0)
    {
        abort_temp_file(fp, tmp_path);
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
        abort_temp_file(fp, tmp_path);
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

// Open record file for reading and appending, creating it with owner-only permissions if missing
static FILE *open_record_append(void)
{
#if defined(_WIN32)
    return fopen(RECORD_FILE, "a+");
#else
    int fd = open(RECORD_FILE, O_RDWR | O_CREAT | O_APPEND, S_IRUSR | S_IWUSR);
    if (fd < 0)
        return NULL;
    (void)fchmod(fd, S_IRUSR | S_IWUSR);
    FILE *fp = fdopen(fd, "a+");
    if (fp == NULL)
        close(fd);
    return fp;
#endif
}

// Append a structured audit event without passwords or sensitive personal details
static void audit_log_event(const char *action, int acc_no, const char *detail)
{
    time_t now = time(NULL);
    struct tm utc_tm;
    char ts[32];
    FILE *fp = NULL;

#if defined(_WIN32)
    if (gmtime_s(&utc_tm, &now) != 0)
        snprintf(ts, sizeof(ts), "unknown");
    else if (strftime(ts, sizeof(ts), "%Y-%m-%dT%H:%M:%SZ", &utc_tm) == 0)
        snprintf(ts, sizeof(ts), "unknown");
    fp = fopen(AUDIT_LOG_FILE, "a");
#else
    if (gmtime_r(&now, &utc_tm) == NULL)
        snprintf(ts, sizeof(ts), "unknown");
    else if (strftime(ts, sizeof(ts), "%Y-%m-%dT%H:%M:%SZ", &utc_tm) == 0)
        snprintf(ts, sizeof(ts), "unknown");
    {
        int fd = open(AUDIT_LOG_FILE, O_WRONLY | O_CREAT | O_APPEND, S_IRUSR | S_IWUSR);
        if (fd >= 0)
        {
            (void)fchmod(fd, S_IRUSR | S_IWUSR);
            fp = fdopen(fd, "a");
            if (fp == NULL)
                close(fd);
        }
    }
#endif
    if (fp == NULL)
        return;
    if (acc_no >= 0)
        (void)fprintf(fp, "%s action=%s account=%d detail=%s\n", ts, action, acc_no, detail);
    else
        (void)fprintf(fp, "%s action=%s account=- detail=%s\n", ts, action, detail);
    (void)fflush(fp);
#if !defined(_WIN32)
    (void)fsync(fileno(fp));
#endif
    (void)fclose(fp);
}

// Wipe global sensitive record buffers
static void wipe_record_buffers(void)
{
    auth_secure_zero(&add, sizeof(add));
    auth_secure_zero(&upd, sizeof(upd));
    auth_secure_zero(&check, sizeof(check));
    auth_secure_zero(&rem, sizeof(rem));
    auth_secure_zero(&transaction, sizeof(transaction));
}

typedef enum
{
    ACC_INVALID = 0,
    ACC_SAVING = 1,
    ACC_CURRENT = 2,
    ACC_FIXED1 = 3,
    ACC_FIXED2 = 4,
    ACC_FIXED3 = 5
} AccountType;

static const char *account_type_name(AccountType type)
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

static int is_leap_year(int year)
{
    return (year % 4 == 0 && year % 100 != 0) || (year % 400 == 0);
}

static int days_in_month(int month, int year)
{
    static const int days[12] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    if (month < 1 || month > 12)
        return 0;
    if (month == 2 && is_leap_year(year))
        return 29;
    return days[month - 1];
}

static int is_valid_date(int month, int day, int year)
{
    int max_day;
    if (year < 1900 || year > 2100)
        return 0;
    max_day = days_in_month(month, year);
    return max_day > 0 && day >= 1 && day <= max_day;
}

static int is_valid_age(int age, int dob_month, int dob_day, int dob_year,
                        int ref_month, int ref_day, int ref_year)
{
    int computed;
    if (age < 0 || age > 130 || dob_year > ref_year)
        return 0;
    computed = ref_year - dob_year;
    if (ref_month < dob_month || (ref_month == dob_month && ref_day < dob_day))
        computed--;
    return computed >= 0 && computed <= 130 && (age == computed || age == computed + 1);
}

static int is_valid_amount(int64_t amount)
{
    return amount > 0 && amount <= MAX_AMOUNT_UGX;
}

static int is_valid_citizenship(const char *s)
{
    size_t len = strlen(s);
    if (len < 5 || len > 31)
        return 0;
    for (size_t i = 0; i < len; i++)
    {
        unsigned char c = (unsigned char)s[i];
        if (!isalnum(c) && c != '-')
            return 0;
    }
    return 1;
}

static int is_valid_phone(const char *s)
{
    size_t i = 0;
    size_t digits = 0;
    if (s[0] == '+')
        i = 1;
    for (; s[i] != '\0'; i++)
    {
        if (!isdigit((unsigned char)s[i]))
            return 0;
        digits++;
    }
    return digits >= 7 && digits <= 15;
}

static int confirm_action(const char *prompt)
{
    char buf[16];
    printf("%s", prompt);
    if (read_token(buf, sizeof(buf)) != 0)
        return 0;
    return str_casecmp(buf, "y") == 0 || str_casecmp(buf, "yes") == 0;
}
//the Menu function with all available options to run this program. Using the Switch Statement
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
        clear_screen();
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
        clear_screen();
        if (choice == 0 || choice == 1 || choice == 2)
            return choice;
        printf("\nInvalid choice. Enter 0, 1, or 2.\n");
    }
}

void menu(void)
{
    int running = 1;
    while (running)
    {
        int choice = -1;
        clear_screen();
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

        clear_screen();
        switch (choice)
        {
            case 1: running = new_acc(); break;
            case 2: running = edit(); break;
            case 3: running = transact(); break;
            case 4: running = see(); break;
            case 5: running = erase(); break;
            case 6: running = view_list(); break;
            case 7: running = change_password(); break;
            case 8: running = 0; break;
            default:
                printf("\nInvalid choice. Please enter a number from 1 to 8.\n");
                break;
        }
    }
    exit_app();
}

/*Opening New Accounts with information being stored using a File Pointer *ptr to record.dat
The User is required to feed in all the information needed to Open an  Account*/
static int new_acc(void)
{
    FILE *ptr;
    int lock_fd;
    int hdr_rc;
    int rc;
    int type_choice = 0;
    const char *type_name = NULL;
    AccountRecord new_rec;
    AccountRecord existing;

    memset(&new_rec, 0, sizeof(new_rec));
    memset(&existing, 0, sizeof(existing));

    lock_fd = acquire_lock();
    if (lock_fd < 0)
    {
        printf("\nUnable to acquire data file lock.\n");
        return 1;
    }
    ptr = open_record_append();
    if (ptr == NULL)
    {
        release_lock(lock_fd);
        printf("\nUnable to open record file.\n");
        return 1;
    }
    rewind(ptr);
    hdr_rc = read_record_header(ptr);
    if (hdr_rc == -1)
    {
        (void)fclose(ptr);
        release_lock(lock_fd);
        printf("\nRecord file header is invalid or unsupported.\n");
        return 1;
    }
    if (hdr_rc == 1)
    {
        if (write_record_header(ptr) != 0 || fflush(ptr) != 0)
        {
            (void)fclose(ptr);
            release_lock(lock_fd);
            printf("\nError initializing record file.\n");
            return 1;
        }
    }

    while (1)
    {
        int duplicate = 0;
        clear_screen();
        printf("\t\t\tCreate a New Sacco Account");
        printf("\n\n\nEnter Current Date (MM/DD/YYYY): ");
        if (read_date(&new_rec.deposit.month, &new_rec.deposit.day, &new_rec.deposit.year) != 0 ||
            !is_valid_date(new_rec.deposit.month, new_rec.deposit.day, new_rec.deposit.year))
        {
            printf("\nInvalid current date.\n");
            (void)fclose(ptr);
            release_lock(lock_fd);
            return 1;
        }
        printf("\nEnter Account Number: ");
        if (read_int(&new_rec.acc_no) != 0 || new_rec.acc_no <= 0)
        {
            printf("\nInvalid account number. Must be a positive integer.\n");
            (void)fclose(ptr);
            release_lock(lock_fd);
            return 1;
        }
        rewind(ptr);
        if (read_record_header(ptr) != 0)
        {
            (void)fclose(ptr);
            release_lock(lock_fd);
            printf("\nError reading record file header.\n");
            return 1;
        }
        while ((rc = read_record_line(ptr, &existing)) != 0)
        {
            if (rc < 0)
            {
                printf("\nWarning: skipped a corrupted record line.\n");
                continue;
            }
            if (existing.acc_no == new_rec.acc_no)
            {
                duplicate = 1;
                break;
            }
        }
        if (duplicate)
        {
            printf("Account No. Already in Use!\n");
            continue;
        }
        break;
    }

    new_rec.last_tx = new_rec.deposit;

    printf("\nEnter Name: ");
    if (read_text(new_rec.name, sizeof(new_rec.name)) != 0)
    {
        printf("\nInvalid name.\n");
        (void)fclose(ptr); release_lock(lock_fd); return 1;
    }
    printf("\nEnter Date of Birth (MM/DD/YYYY): ");
    if (read_date(&new_rec.dob.month, &new_rec.dob.day, &new_rec.dob.year) != 0 ||
        !is_valid_date(new_rec.dob.month, new_rec.dob.day, new_rec.dob.year))
    {
        printf("\nInvalid date of birth.\n");
        (void)fclose(ptr); release_lock(lock_fd); return 1;
    }
    printf("\nEnter Age: ");
    if (read_int(&new_rec.age) != 0 ||
        !is_valid_age(new_rec.age, new_rec.dob.month, new_rec.dob.day, new_rec.dob.year,
                      new_rec.deposit.month, new_rec.deposit.day, new_rec.deposit.year))
    {
        printf("\nInvalid age for the provided date of birth.\n");
        (void)fclose(ptr); release_lock(lock_fd); return 1;
    }
    printf("\nEnter Address: ");
    if (read_text(new_rec.address, sizeof(new_rec.address)) != 0)
    {
        printf("\nInvalid address.\n");
        (void)fclose(ptr); release_lock(lock_fd); return 1;
    }
    printf("\nEnter Citizenship Number: ");
    if (read_token(new_rec.citizenship, sizeof(new_rec.citizenship)) != 0 ||
        !is_valid_citizenship(new_rec.citizenship))
    {
        printf("\nInvalid citizenship number.\n");
        (void)fclose(ptr); release_lock(lock_fd); return 1;
    }
    printf("\nEnter Phone Number: ");
    if (read_token(new_rec.phone, sizeof(new_rec.phone)) != 0 || !is_valid_phone(new_rec.phone))
    {
        printf("\nInvalid phone number.\n");
        (void)fclose(ptr); release_lock(lock_fd); return 1;
    }
    printf("\nEnter Amount to Deposit (UGX): ");
    if (read_i64(&new_rec.amt) != 0 || !is_valid_amount(new_rec.amt))
    {
        printf("\nInvalid deposit amount. Must be greater than zero.\n");
        (void)fclose(ptr); release_lock(lock_fd); return 1;
    }
    printf("\nType of Account:\n\t1. Saving\n\t2. Current\n\t3. Fixed1 (for 1 Year)\n\t4. Fixed2 (for 2 Years)\n\t5. Fixed3 (for 3 Years)\n\n\tEnter Your Choice (1-5): ");
    if (read_int(&type_choice) != 0 || (type_name = account_type_name((AccountType)type_choice)) == NULL)
    {
        printf("\nInvalid account type choice.\n");
        (void)fclose(ptr); release_lock(lock_fd); return 1;
    }
    strncpy(new_rec.acc_type, type_name, sizeof(new_rec.acc_type) - 1);
    new_rec.acc_type[sizeof(new_rec.acc_type) - 1] = '\0';

    if (write_record_line(ptr, &new_rec) != 0 || fflush(ptr) != 0)
    {
        (void)fclose(ptr);
        release_lock(lock_fd);
        printf("\nError writing account record.\n");
        return 1;
    }
#if !defined(_WIN32)
    (void)fsync(fileno(ptr));
#endif
    if (fclose(ptr) != 0)
    {
        release_lock(lock_fd);
        printf("\nError closing account record file.\n");
        return 1;
    }
    release_lock(lock_fd);
    audit_log_event("account_create", new_rec.acc_no, new_rec.acc_type);
    auth_secure_zero(&new_rec, sizeof(new_rec));
    auth_secure_zero(&existing, sizeof(existing));
    printf("\nAccount Created Successfully!");
    return prompt_post_action();
}

/*Modifying of Existing Accounts. Only the Address or Phone Number of an Existing Account can be Updated.
Updates are written to a unique temporary file and atomically renamed.*/
static int edit(void)
{
    while (1)
    {
        int choice, test = 0, write_ok = 1, old_ok, commit_ok, rc, target_acc = 0;
        char tmp_path[64];
        AccountRecord rec;
        FILE *old = NULL;
        FILE *newrec = NULL;
        int lock_fd = acquire_lock();
        if (lock_fd < 0)
        {
            printf("\nUnable to acquire data file lock.\n");
            return 1;
        }
        old = fopen(RECORD_FILE, "r");
        if (old == NULL)
        {
            release_lock(lock_fd);
            printf("\nNo records found yet.\n");
            return 1;
        }
        if (read_record_header(old) != 0)
        {
            (void)fclose(old);
            release_lock(lock_fd);
            printf("\nRecord file header is invalid or unsupported.\n");
            return 1;
        }
        newrec = open_temp_file("record.tmp", tmp_path, sizeof(tmp_path));
        if (newrec == NULL || write_record_header(newrec) != 0)
        {
            (void)fclose(old);
            abort_temp_file(newrec, tmp_path);
            release_lock(lock_fd);
            printf("\nUnable to create temporary file.\n");
            return 1;
        }

        printf("\nEnter the Account No. of the Client whose Info you want to change: ");
        if (read_int(&target_acc) != 0)
        {
            (void)fclose(old);
            abort_temp_file(newrec, tmp_path);
            release_lock(lock_fd);
            return 1;
        }
        while ((rc = read_record_line(old, &rec)) != 0)
        {
            if (rc < 0)
            {
                printf("\nWarning: skipped a corrupted record line.\n");
                continue;
            }
            if (rec.acc_no == target_acc)
            {
                test = 1;
                printf("\nWhich Information do you want to Change? \n1. Address\n2. Phone Number \n\nEnter Your Choice: ");
                if (read_int(&choice) != 0) { choice = -1; }
                clear_screen();
                if (choice == 1)
                {
                    char new_addr[sizeof(rec.address)];
                    printf("Enter New Address: ");
                    if (read_text(new_addr, sizeof(new_addr)) != 0)
                    {
                        printf("Invalid address. Record was not modified.\n");
                    }
                    else
                    {
                        strncpy(rec.address, new_addr, sizeof(rec.address) - 1);
                        rec.address[sizeof(rec.address) - 1] = '\0';
                        audit_log_event("account_edit_address", rec.acc_no, "ok");
                        printf("Changes Saved!");
                    }
                }
                else if (choice == 2)
                {
                    char new_phone[sizeof(rec.phone)];
                    printf("Enter New Phone Number: ");
                    if (read_token(new_phone, sizeof(new_phone)) != 0 || !is_valid_phone(new_phone))
                    {
                        printf("Invalid phone number. Record was not modified.\n");
                    }
                    else
                    {
                        strncpy(rec.phone, new_phone, sizeof(rec.phone) - 1);
                        rec.phone[sizeof(rec.phone) - 1] = '\0';
                        audit_log_event("account_edit_phone", rec.acc_no, "ok");
                        printf("Changes Saved!");
                    }
                }
                else
                {
                    printf("Invalid choice. Record was not modified.\n");
                }
            }
            if (write_record_line(newrec, &rec) != 0)
                write_ok = 0;
        }
        auth_secure_zero(&rec, sizeof(rec));
        old_ok = (fclose(old) == 0);
        if (write_ok)
            commit_ok = (commit_temp_file(newrec, tmp_path, RECORD_FILE) == 0);
        else
        {
            abort_temp_file(newrec, tmp_path);
            commit_ok = 0;
        }
        release_lock(lock_fd);
        if (!old_ok || !commit_ok)
        {
            printf("\nError updating record file. Original data was preserved.\n");
            return 1;
        }
        if (test != 1)
        {
            int next;
            clear_screen();
            printf("\nRecord not Found!\a\a\a");
            next = prompt_not_found_action();
            if (next == 0)
                continue;
            return next == 1 ? 1 : 0;
        }
        return prompt_post_action();
    }
}

/*Make transactions 
Deposit and Withdraw from Saving and Current Accounts.
Can't withdraw from fixed accounts*/
static int transact(void)
{
    while (1)
    {
        int choice, test = 0, blocked = 0, write_ok = 1, old_ok, commit_ok, rc, target_acc = 0;
        char tmp_path[64];
        AccountRecord rec;
        FILE *old = NULL;
        FILE *newrec = NULL;
        int lock_fd = acquire_lock();
        if (lock_fd < 0)
        {
            printf("\nUnable to acquire data file lock.\n");
            return 1;
        }
        old = fopen(RECORD_FILE, "r");
        if (old == NULL)
        {
            release_lock(lock_fd);
            printf("\nNo records found yet.\n");
            return 1;
        }
        if (read_record_header(old) != 0)
        {
            (void)fclose(old);
            release_lock(lock_fd);
            printf("\nRecord file header is invalid or unsupported.\n");
            return 1;
        }
        newrec = open_temp_file("record.tmp", tmp_path, sizeof(tmp_path));
        if (newrec == NULL || write_record_header(newrec) != 0)
        {
            (void)fclose(old);
            abort_temp_file(newrec, tmp_path);
            release_lock(lock_fd);
            printf("\nUnable to create temporary file.\n");
            return 1;
        }

        printf("Enter the Account No. of the Client: ");
        if (read_int(&target_acc) != 0)
        {
            (void)fclose(old);
            abort_temp_file(newrec, tmp_path);
            release_lock(lock_fd);
            return 1;
        }
        while ((rc = read_record_line(old, &rec)) != 0)
        {
            if (rc < 0)
            {
                printf("\nWarning: skipped a corrupted record line.\n");
                continue;
            }
            if (rec.acc_no == target_acc)
            {
                int64_t tx_amt = 0;
                int64_t updated_amt = 0;
                test = 1;
                if (str_casecmp(rec.acc_type, "Fixed1") == 0 ||
                    str_casecmp(rec.acc_type, "Fixed2") == 0 ||
                    str_casecmp(rec.acc_type, "Fixed3") == 0)
                {
                    blocked = 1;
                    break;
                }
                printf("\n\nDo you want to\n1. Deposit\n2. Withdraw \n\nEnter Your Choice: ");
                if (read_int(&choice) != 0) { choice = -1; }
                if (choice == 1)
                {
                    printf("Enter the Amount you want to Deposit (UGX): ");
                    if (read_i64(&tx_amt) != 0 || !is_valid_amount(tx_amt))
                    {
                        printf("\nInvalid deposit amount. Transaction cancelled.\n");
                    }
                    else if (safe_add_i64(rec.amt, tx_amt, &updated_amt) != 0 || updated_amt > MAX_AMOUNT_UGX)
                    {
                        printf("\nDeposit amount exceeds allowed balance. Transaction cancelled.\n");
                    }
                    else
                    {
                        rec.amt = updated_amt;
                        rec.last_tx = today_utc_date();
                        audit_log_event("deposit", rec.acc_no, "ok");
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
                    else if (tx_amt > rec.amt || safe_sub_i64(rec.amt, tx_amt, &updated_amt) != 0)
                    {
                        audit_log_event("withdraw_denied", rec.acc_no, "insufficient_balance");
                        printf("\nInsufficient balance. Withdrawal cancelled.\n");
                    }
                    else
                    {
                        rec.amt = updated_amt;
                        rec.last_tx = today_utc_date();
                        audit_log_event("withdraw", rec.acc_no, "ok");
                        printf("\n\nWithdrawal successful.");
                    }
                }
                else
                {
                    printf("\nInvalid choice. No transaction made.\n");
                }
            }
            if (write_record_line(newrec, &rec) != 0)
                write_ok = 0;
        }
        auth_secure_zero(&rec, sizeof(rec));
        if (blocked)
        {
            (void)fclose(old);
            abort_temp_file(newrec, tmp_path);
            release_lock(lock_fd);
            audit_log_event("fixed_tx_blocked", target_acc, "blocked");
            printf("\a\a\a\n\nYou Cannot Deposit or Withdraw Cash on Fixed Accounts!\n");
            return 1;
        }
        old_ok = (fclose(old) == 0);
        if (write_ok)
            commit_ok = (commit_temp_file(newrec, tmp_path, RECORD_FILE) == 0);
        else
        {
            abort_temp_file(newrec, tmp_path);
            commit_ok = 0;
        }
        release_lock(lock_fd);
        if (!old_ok || !commit_ok)
        {
            printf("\nError updating record file. Original data was preserved.\n");
            return 1;
        }
        if (test != 1)
        {
            int next;
            printf("\n\nRecord not found!!");
            next = prompt_not_found_action();
            if (next == 0)
                continue;
            return next == 1 ? 1 : 0;
        }
        return prompt_post_action();
    }
}

//Function to view the details of an individual client. You can check using an Account Number or Name
static int see(void)
{
    while (1)
    {
        FILE *ptr;
        int test = 0, rate, choice, months, rc, target_acc = 0;
        char target_name[60];
        int64_t intrst;
        AccountRecord rec;

        ptr = fopen(RECORD_FILE, "r");
        if (ptr == NULL)
        {
            printf("\nNo records found yet.\n");
            return 1;
        }
        if (read_record_header(ptr) != 0)
        {
            (void)fclose(ptr);
            printf("\nRecord file header is invalid or unsupported.\n");
            return 1;
        }
        printf("Do you want to check by\n1. Account No.\n2. Name\nEnter Your Choice: ");
        if (read_int(&choice) != 0) { choice = -1; }
        if (choice == 1)
        {
            printf("Enter the Account No.: ");
            if (read_int(&target_acc) != 0) { (void)fclose(ptr); return 1; }
        }
        else if (choice == 2)
        {
            printf("Enter Name: ");
            if (read_text(target_name, sizeof(target_name)) != 0) { (void)fclose(ptr); return 1; }
        }

        if (choice == 1 || choice == 2)
        {
            clear_screen();
            while ((rc = read_record_line(ptr, &rec)) != 0)
            {
                if (rc < 0)
                {
                    printf("\nWarning: skipped a corrupted record line.\n");
                    continue;
                }
                if ((choice == 1 && rec.acc_no == target_acc) ||
                    (choice == 2 && str_casecmp(rec.name, target_name) == 0))
                {
                    test = 1;
                    printf("\nAccount No.: %d\nName: %s\nDate of Birth: %d/%d/%d\nAge: %d\nAddress: %s\nCitizenship No: %s\nPhone Number: %s\nType Of Account: %s\nAmount deposited (UGX): %" PRId64 "\nDate Of Deposit: %d/%d/%d\nLast Transaction Date: %d/%d/%d\n",
                           rec.acc_no, rec.name, rec.dob.month, rec.dob.day, rec.dob.year,
                           rec.age, rec.address, rec.citizenship, rec.phone,
                           rec.acc_type, rec.amt,
                           rec.deposit.month, rec.deposit.day, rec.deposit.year,
                           rec.last_tx.month, rec.last_tx.day, rec.last_tx.year);
                    if (str_casecmp(rec.acc_type, "Fixed1") == 0)
                    {
                        months = 12; rate = 9;
                        intrst = interest_ugx(rec.amt, rate, months);
                        printf("\nYou will get (UGX) %" PRId64 " as Interest on %d/%d/%d\n",
                               intrst, rec.deposit.month, rec.deposit.day, rec.deposit.year + 1);
                    }
                    else if (str_casecmp(rec.acc_type, "Fixed2") == 0)
                    {
                        months = 24; rate = 11;
                        intrst = interest_ugx(rec.amt, rate, months);
                        printf("\nYou will get (UGX) %" PRId64 " as Interest on %d/%d/%d\n",
                               intrst, rec.deposit.month, rec.deposit.day, rec.deposit.year + 2);
                    }
                    else if (str_casecmp(rec.acc_type, "Fixed3") == 0)
                    {
                        months = 36; rate = 13;
                        intrst = interest_ugx(rec.amt, rate, months);
                        printf("\nYou will get UGX %" PRId64 " as Interest on %d/%d/%d\n",
                               intrst, rec.deposit.month, rec.deposit.day, rec.deposit.year + 3);
                    }
                    else if (str_casecmp(rec.acc_type, "Saving") == 0)
                    {
                        months = 1; rate = 8;
                        intrst = interest_ugx(rec.amt, rate, months);
                        printf("\nYou will get UGX %" PRId64 " as Interest on %d of every month\n",
                               intrst, rec.deposit.day);
                    }
                    else if (str_casecmp(rec.acc_type, "Current") == 0)
                    {
                        printf("\nYou will get no Interest\n");
                    }
                    printf("----------------------------------------\n");
                }
            }
        }
        auth_secure_zero(&rec, sizeof(rec));
        (void)fclose(ptr);

        if (test != 1)
        {
            int next;
            clear_screen();
            printf("\nRecord not Found!!\a\a\a");
            next = prompt_not_found_action();
            if (next == 0)
                continue;
            return next == 1 ? 1 : 0;
        }
        return prompt_post_action();
    }
}

//Function to Delete an Account from the program that is stored in files
static int erase(void)
{
    while (1)
    {
        FILE *old = NULL;
        FILE *newrec = NULL;
        char tmp_path[64];
        AccountRecord rec;
        int test = 0, write_ok = 1, old_ok, commit_ok, rc, target_acc = 0;
        int lock_fd = acquire_lock();
        if (lock_fd < 0)
        {
            printf("\nUnable to acquire data file lock.\n");
            return 1;
        }
        old = fopen(RECORD_FILE, "r");
        if (old == NULL)
        {
            release_lock(lock_fd);
            printf("\nNo records found yet.\n");
            return 1;
        }
        if (read_record_header(old) != 0)
        {
            (void)fclose(old);
            release_lock(lock_fd);
            printf("\nRecord file header is invalid or unsupported.\n");
            return 1;
        }
        newrec = open_temp_file("record.tmp", tmp_path, sizeof(tmp_path));
        if (newrec == NULL || write_record_header(newrec) != 0)
        {
            (void)fclose(old);
            abort_temp_file(newrec, tmp_path);
            release_lock(lock_fd);
            printf("\nUnable to create temporary file.\n");
            return 1;
        }
        printf("Enter the Account No. of the Client you want to Delete: ");
        if (read_int(&target_acc) != 0)
        {
            (void)fclose(old);
            abort_temp_file(newrec, tmp_path);
            release_lock(lock_fd);
            return 1;
        }
        while ((rc = read_record_line(old, &rec)) != 0)
        {
            if (rc < 0)
            {
                printf("\nWarning: skipped a corrupted record line.\n");
                continue;
            }
            if (rec.acc_no != target_acc)
            {
                if (write_record_line(newrec, &rec) != 0)
                    write_ok = 0;
            }
            else
            {
                test++;
                if (confirm_action("Confirm delete of this account (y/n): "))
                {
                    audit_log_event("account_delete", rec.acc_no, "confirmed");
                    printf("\nRecord Deleted Successfully!\n");
                }
                else
                {
                    audit_log_event("account_delete_cancel", rec.acc_no, "cancelled");
                    printf("\nDeletion cancelled. Record kept.\n");
                    if (write_record_line(newrec, &rec) != 0)
                        write_ok = 0;
                }
            }
        }
        auth_secure_zero(&rec, sizeof(rec));
        old_ok = (fclose(old) == 0);
        if (write_ok)
            commit_ok = (commit_temp_file(newrec, tmp_path, RECORD_FILE) == 0);
        else
        {
            abort_temp_file(newrec, tmp_path);
            commit_ok = 0;
        }
        release_lock(lock_fd);
        if (!old_ok || !commit_ok)
        {
            printf("\nError updating record file. Original data was preserved.\n");
            return 1;
        }
        if (test == 0)
        {
            int next;
            printf("\nRecord not Found!\a\a\a");
            next = prompt_not_found_action();
            if (next == 0)
                continue;
            return next == 1 ? 1 : 0;
        }
        return prompt_post_action();
    }
}

//Function to View the list of clients at the Sacco
static int view_list(void)
{
    FILE *view;
    AccountRecord rec;
    int test = 0, rc;
    view = fopen(RECORD_FILE, "r");
    if (view == NULL)
    {
        printf("\nNo Records!\n");
        return prompt_post_action();
    }
    if (read_record_header(view) != 0)
    {
        (void)fclose(view);
        printf("\nRecord file header is invalid or unsupported.\n");
        return prompt_post_action();
    }
    clear_screen();
    printf("\nAccount No. \t\tName \t\tAddress \t\tPhone \n");
    while ((rc = read_record_line(view, &rec)) != 0)
    {
        if (rc < 0)
        {
            printf("\nWarning: skipped a corrupted record line.\n");
            continue;
        }
        printf("\n%6d\t\t %10s\t\t%10s\t\t%s", rec.acc_no, rec.name, rec.address, rec.phone);
        test++;
    }
    auth_secure_zero(&rec, sizeof(rec));
    (void)fclose(view);
    if (test == 0)
    {
        clear_screen();
        printf("\nNo Records!\n");
    }
    return prompt_post_action();
}

// Read a password without echoing characters on interactive terminals
static int read_password(const char *prompt, char *buf, size_t size)
{
    int rc;
#if defined(_WIN32)
    HANDLE hin = GetStdHandle(STD_INPUT_HANDLE);
    DWORD mode = 0;
    int restore = 0;
    printf("%s", prompt);
    fflush(stdout);
    if (_isatty(_fileno(stdin)) && GetConsoleMode(hin, &mode))
    {
        SetConsoleMode(hin, mode & ~(DWORD)ENABLE_ECHO_INPUT);
        restore = 1;
    }
    rc = read_line(buf, size);
    if (restore)
    {
        SetConsoleMode(hin, mode);
        putchar('\n');
        fflush(stdout);
    }
#else
    struct termios oldt;
    int restore = 0;
    printf("%s", prompt);
    fflush(stdout);
    if (isatty(fileno(stdin)) && tcgetattr(fileno(stdin), &oldt) == 0)
    {
        struct termios newt = oldt;
        newt.c_lflag &= (tcflag_t)~ECHO;
        if (tcsetattr(fileno(stdin), TCSANOW, &newt) == 0)
            restore = 1;
    }
    rc = read_line(buf, size);
    if (restore)
    {
        tcsetattr(fileno(stdin), TCSANOW, &oldt);
        putchar('\n');
        fflush(stdout);
    }
#endif
    return rc;
}

// Delay briefly after a failed interactive login attempt
static void delay_after_failure(void)
{
#if defined(_WIN32)
    if (_isatty(_fileno(stdin)))
        Sleep(1000);
#else
    if (isatty(fileno(stdin)))
    {
        struct timespec ts;
        ts.tv_sec = 1;
        ts.tv_nsec = 0;
        nanosleep(&ts, NULL);
    }
#endif
}

// Hash password with random salt and save to password file with owner-only permissions
static int save_password_hash(const char *password)
{
    uint8_t salt[AUTH_SALT_LEN];
    uint8_t hash[AUTH_SHA256_LEN];
    char salt_hex[AUTH_SALT_LEN * 2 + 1];
    char hash_hex[AUTH_SHA256_LEN * 2 + 1];
    char tmp_path[64];
    FILE *fp = NULL;
    int lock_fd;
    int ok = -1;

    if (auth_random_bytes(salt, sizeof(salt)) != 0)
        return -1;
    auth_pbkdf2_hmac_sha256((const uint8_t *)password, strlen(password),
                            salt, sizeof(salt),
                            AUTH_DEFAULT_ITERATIONS,
                            hash, sizeof(hash));
    auth_bytes_to_hex(salt, sizeof(salt), salt_hex);
    auth_bytes_to_hex(hash, sizeof(hash), hash_hex);

    lock_fd = acquire_lock();
    if (lock_fd >= 0)
    {
        fp = open_temp_file("password.tmp", tmp_path, sizeof(tmp_path));
        if (fp != NULL)
        {
            if (fprintf(fp, "v1:%u:%s:%s\n", AUTH_DEFAULT_ITERATIONS, salt_hex, hash_hex) < 0)
            {
                abort_temp_file(fp, tmp_path);
            }
            else if (commit_temp_file(fp, tmp_path, PASSWORD_FILE) == 0)
            {
                ok = 0;
            }
        }
        release_lock(lock_fd);
    }

    auth_secure_zero(salt, sizeof(salt));
    auth_secure_zero(hash, sizeof(hash));
    auth_secure_zero(salt_hex, sizeof(salt_hex));
    auth_secure_zero(hash_hex, sizeof(hash_hex));
    return ok;
}

// Verify password against stored salted hash using constant-time comparison
// Returns 1 on match, 0 on mismatch, -1 on missing or corrupt password file
static int verify_password(const char *password)
{
    char line[256];
    char *p1;
    char *p2;
    char *p3;
    char *end = NULL;
    unsigned long iter_ul;
    uint8_t salt[AUTH_SALT_LEN];
    uint8_t stored[AUTH_SHA256_LEN];
    uint8_t derived[AUTH_SHA256_LEN];
    FILE *fp = fopen(PASSWORD_FILE, "r");
    size_t len;
    int result = -1;

    memset(salt, 0, sizeof(salt));
    memset(stored, 0, sizeof(stored));
    memset(derived, 0, sizeof(derived));

    if (fp == NULL)
        return -1;
    if (fgets(line, (int)sizeof(line), fp) == NULL)
    {
        (void)fclose(fp);
        return -1;
    }
    (void)fclose(fp);

    len = strlen(line);
    while (len > 0 && (line[len - 1] == '\n' || line[len - 1] == '\r'))
        line[--len] = '\0';

    do
    {
        if (strncmp(line, "v1:", 3) != 0)
            break;
        p1 = line + 3;
        p2 = strchr(p1, ':');
        if (p2 == NULL)
            break;
        *p2++ = '\0';
        p3 = strchr(p2, ':');
        if (p3 == NULL)
            break;
        *p3++ = '\0';

        errno = 0;
        iter_ul = strtoul(p1, &end, 10);
        if (errno != 0 || end == p1 || *end != '\0' ||
            iter_ul < MIN_AUTH_ITERATIONS || iter_ul > MAX_AUTH_ITERATIONS)
        {
            break;
        }
        if (auth_hex_to_bytes(p2, salt, sizeof(salt)) != 0 ||
            auth_hex_to_bytes(p3, stored, sizeof(stored)) != 0)
        {
            break;
        }
        auth_pbkdf2_hmac_sha256((const uint8_t *)password, strlen(password),
                                salt, sizeof(salt),
                                (uint32_t)iter_ul,
                                derived, sizeof(derived));
        result = auth_ct_mem_equal(derived, stored, sizeof(stored)) ? 1 : 0;
    } while (0);

    auth_secure_zero(line, sizeof(line));
    auth_secure_zero(salt, sizeof(salt));
    auth_secure_zero(stored, sizeof(stored));
    auth_secure_zero(derived, sizeof(derived));
    return result;
}

// Prompt user to create and confirm a new password
static int setup_password(void)
{
    char p1[MAX_PASSWORD_LEN + 1];
    char p2[MAX_PASSWORD_LEN + 1];
    int ok = -1;

    for (int attempt = 0; attempt < MAX_LOGIN_ATTEMPTS; attempt++)
    {
        int rc1 = read_password("\nEnter new password (minimum 8 characters): ", p1, sizeof(p1));
        if (rc1 == -1)
            break;
        if (rc1 != 0 || strlen(p1) < MIN_PASSWORD_LEN)
        {
            printf("\nPassword must be between %d and %d characters.\n",
                   MIN_PASSWORD_LEN, MAX_PASSWORD_LEN);
            auth_secure_zero(p1, sizeof(p1));
            continue;
        }
        int rc2 = read_password("Confirm new password: ", p2, sizeof(p2));
        if (rc2 == -1)
            break;
        if (rc2 != 0 || strcmp(p1, p2) != 0)
        {
            printf("\nPasswords do not match. Please try again.\n");
            auth_secure_zero(p1, sizeof(p1));
            auth_secure_zero(p2, sizeof(p2));
            continue;
        }
        if (save_password_hash(p1) == 0)
        {
            printf("\nPassword saved securely.\n");
            ok = 0;
        }
        else
        {
            printf("\nError saving password file.\n");
        }
        break;
    }

    auth_secure_zero(p1, sizeof(p1));
    auth_secure_zero(p2, sizeof(p2));
    return ok;
}

// Menu handler to change the system password
static int change_password(void)
{
    char current[MAX_PASSWORD_LEN + 1];
    int rc = read_password("\nEnter current password: ", current, sizeof(current));
    if (rc != 0)
    {
        auth_secure_zero(current, sizeof(current));
        printf("\nInvalid input.\n");
    }
    else
    {
        int ok = verify_password(current);
        auth_secure_zero(current, sizeof(current));
        if (ok != 1)
        {
            audit_log_event("password_change_fail", -1, "wrong_current");
            printf("\nCurrent password is incorrect.\n");
        }
        else if (setup_password() != 0)
        {
            audit_log_event("password_change_fail", -1, "setup_aborted");
            printf("\nPassword was not changed.\n");
        }
        else
        {
            audit_log_event("password_change_ok", -1, "updated");
        }
    }
    return 1;
}

// Main entry point handling first-run password setup and rate-limited login
int main(void)
{
    FILE *check_fp;
    char pass[MAX_PASSWORD_LEN + 1];
#if !defined(_WIN32)
    (void)umask(S_IRWXG | S_IRWXO);
#endif
    check_fp = fopen(PASSWORD_FILE, "r");

    printf("\n\n\t\t Welcome to Karugutu Sacco\n\n");
    if (check_fp == NULL)
    {
        printf("\tFirst-time setup: create a system password.\n");
        if (setup_password() != 0)
        {
            fprintf(stderr, "Setup cancelled or failed.\n");
            return 1;
        }
        audit_log_event("password_setup", -1, "ok");
        clear_screen();
        menu();
        wipe_record_buffers();
        return 0;
    }
    fclose(check_fp);

    for (int attempt = 1; attempt <= MAX_LOGIN_ATTEMPTS; attempt++)
    {
        int rc = read_password("\n\t\t Enter password to login: ", pass, sizeof(pass));
        if (rc == -1)
        {
            auth_secure_zero(pass, sizeof(pass));
            return 1;
        }
        int ok = (rc == 0) ? verify_password(pass) : 0;
        auth_secure_zero(pass, sizeof(pass));

        if (ok == 1)
        {
            audit_log_event("login_ok", -1, "ok");
            clear_screen();
            menu();
            wipe_record_buffers();
            return 0;
        }
        if (ok == -1)
        {
            fprintf(stderr, "\nPassword file is missing or unreadable.\n");
            return 1;
        }
        audit_log_event("login_fail", -1, "wrong_password");
        printf("\n\t\tWrong password (%d of %d).\n", attempt, MAX_LOGIN_ATTEMPTS);
        if (attempt < MAX_LOGIN_ATTEMPTS)
            delay_after_failure();
    }

    audit_log_event("login_lockout", -1, "max_attempts");
    wipe_record_buffers();
    printf("\n\t\tToo many failed attempts. Exiting.\n");
    return 1;
}
