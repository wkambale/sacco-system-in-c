#if !defined(_WIN32)
#define _POSIX_C_SOURCE 200809L
#endif

#include "validation.h"

#include <ctype.h>
#include <errno.h>
#include <limits.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

int str_casecmp(const char *a, const char *b)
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

int is_leap_year(int year)
{
    return (year % 4 == 0 && year % 100 != 0) || (year % 400 == 0);
}

int days_in_month(int month, int year)
{
    static const int days[12] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    if (month < 1 || month > 12)
        return 0;
    if (month == 2 && is_leap_year(year))
        return 29;
    return days[month - 1];
}

int is_valid_date(Date d)
{
    int max_day;
    if (d.year < 1900 || d.year > 2100)
        return 0;
    max_day = days_in_month((int)d.month, (int)d.year);
    return max_day > 0 && d.day >= 1 && d.day <= (uint8_t)max_day;
}

int is_valid_age(int age, Date dob, Date ref)
{
    int computed;
    if (age < 0 || age > 130 || dob.year > ref.year)
        return 0;
    computed = (int)ref.year - (int)dob.year;
    if (ref.month < dob.month || (ref.month == dob.month && ref.day < dob.day))
        computed--;
    return computed >= 0 && computed <= 130 && (age == computed || age == computed + 1);
}

int is_valid_amount(int64_t amount)
{
    return amount > 0 && amount <= MAX_AMOUNT_UGX;
}

int is_valid_citizenship(const char *s)
{
    size_t len = strlen(s);
    if (len < 5 || len >= ACCOUNT_CITIZENSHIP_MAX)
        return 0;
    for (size_t i = 0; i < len; i++)
    {
        unsigned char c = (unsigned char)s[i];
        if (!isalnum(c) && c != '-')
            return 0;
    }
    return 1;
}

int is_valid_phone(const char *s)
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

int safe_add_i64(int64_t a, int64_t b, int64_t *out)
{
    if ((b > 0 && a > INT64_MAX - b) || (b < 0 && a < INT64_MIN - b))
        return -1;
    *out = a + b;
    return 0;
}

int safe_sub_i64(int64_t a, int64_t b, int64_t *out)
{
    if ((b > 0 && a < INT64_MIN + b) || (b < 0 && a > INT64_MAX + b))
        return -1;
    *out = a - b;
    return 0;
}

Date today_utc_date(void)
{
    time_t now = time(NULL);
    struct tm utc_tm;
    Date d = {2025, 1, 1};
#if defined(_WIN32)
    if (gmtime_s(&utc_tm, &now) == 0)
#else
    if (gmtime_r(&now, &utc_tm) != NULL)
#endif
    {
        d.year = (uint16_t)(utc_tm.tm_year + 1900);
        d.month = (uint8_t)(utc_tm.tm_mon + 1);
        d.day = (uint8_t)utc_tm.tm_mday;
    }
    return d;
}

Date add_years_safe(Date d, int years)
{
    int target_year = (int)d.year + years;
    int max_day = days_in_month((int)d.month, target_year);
    Date out = d;
    out.year = (uint16_t)target_year;
    if (max_day > 0 && (int)out.day > max_day)
        out.day = (uint8_t)max_day;
    return out;
}

int parse_date_str(const char *s, Date *out)
{
    char *end = NULL;
    long parts[3];
    const char *p = s;
    char sep = '\0';

    if (strchr(s, '-') != NULL)
        sep = '-';
    else if (strchr(s, '/') != NULL)
        sep = '/';
    else
        return -1;

    for (int i = 0; i < 3; i++)
    {
        errno = 0;
        parts[i] = strtol(p, &end, 10);
        if (errno != 0 || end == p || parts[i] < 0 || parts[i] > 65535)
            return -1;
        p = end;
        if (i < 2)
        {
            if (*p != sep)
                return -1;
            p++;
        }
    }
    if (*p != '\0')
        return -1;
    if (sep == '-')
    {
        out->year = (uint16_t)parts[0];
        out->month = (uint8_t)parts[1];
        out->day = (uint8_t)parts[2];
    }
    else
    {
        out->month = (uint8_t)parts[0];
        out->day = (uint8_t)parts[1];
        out->year = (uint16_t)parts[2];
    }
    return is_valid_date(*out) ? 0 : -1;
}

int parse_int_exact(const char *s, int *out)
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

int parse_u32_exact(const char *s, uint32_t *out)
{
    char *end = NULL;
    unsigned long v;
    if (s[0] == '-' || s[0] == '\0')
        return -1;
    errno = 0;
    v = strtoul(s, &end, 10);
    if (errno != 0 || end == s || *end != '\0' || v > UINT32_MAX)
        return -1;
    *out = (uint32_t)v;
    return 0;
}

int parse_i64_exact(const char *s, int64_t *out)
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
