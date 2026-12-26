#ifndef VALIDATION_H
#define VALIDATION_H

#include "account.h"

#include <stdint.h>

#define MAX_AMOUNT_UGX 1000000000000LL

int str_casecmp(const char *a, const char *b);
int is_leap_year(int year);
int days_in_month(int month, int year);
int is_valid_date(Date d);
int is_valid_age(int age, Date dob, Date ref);
int is_valid_amount(int64_t amount);
int is_valid_citizenship(const char *s);
int is_valid_phone(const char *s);

int safe_add_i64(int64_t a, int64_t b, int64_t *out);
int safe_sub_i64(int64_t a, int64_t b, int64_t *out);

Date today_utc_date(void);
Date add_years_safe(Date d, int years);
int parse_date_str(const char *s, Date *out);
int parse_int_exact(const char *s, int *out);
int parse_u32_exact(const char *s, uint32_t *out);
int parse_i64_exact(const char *s, int64_t *out);

#endif
