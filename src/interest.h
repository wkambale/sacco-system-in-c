#ifndef INTEREST_H
#define INTEREST_H

#include "account.h"

#include <stdint.h>

int interest_rate_for_type(AccountType type);
int interest_months_for_type(AccountType type);
int64_t interest_ugx(int64_t principal, int rate_percent, int months);
Date maturity_date_for_account(const Account *account);

#endif
