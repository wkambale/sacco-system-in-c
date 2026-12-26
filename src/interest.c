#include "interest.h"

#include "validation.h"

#include <limits.h>

int interest_rate_for_type(AccountType type)
{
    switch (type)
    {
        case ACC_FIXED1:  return 9;
        case ACC_FIXED2:  return 11;
        case ACC_FIXED3:  return 13;
        case ACC_SAVING:  return 8;
        case ACC_CURRENT:
        default:          return 0;
    }
}

int interest_months_for_type(AccountType type)
{
    switch (type)
    {
        case ACC_FIXED1:  return 12;
        case ACC_FIXED2:  return 24;
        case ACC_FIXED3:  return 36;
        case ACC_SAVING:  return 1;
        case ACC_CURRENT:
        default:          return 0;
    }
}

int64_t interest_ugx(int64_t principal, int rate_percent, int months)
{
    int64_t factor;
    if (principal <= 0 || rate_percent <= 0 || months <= 0)
        return 0;
    factor = (int64_t)rate_percent * (int64_t)months;
    if (principal > (INT64_MAX - 600) / factor)
        return 0;
    return (principal * factor + 600) / 1200;
}

Date maturity_date_for_account(const Account *account)
{
    int years = interest_months_for_type((AccountType)account->type) / 12;
    return add_years_safe(account->deposit_date, years);
}
