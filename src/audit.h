#ifndef AUDIT_H
#define AUDIT_H

#include <stdint.h>

void audit_log_event(const char *data_dir, const char *action, int64_t acc_no, const char *detail);

#endif
