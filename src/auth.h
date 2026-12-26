#ifndef AUTH_H
#define AUTH_H

#include <stddef.h>

#define MIN_PASSWORD_LEN 8
#define MAX_PASSWORD_LEN 127
#define MAX_LOGIN_ATTEMPTS 3

int auth_password_exists(const char *data_dir);
int auth_save_password(const char *data_dir, const char *password);
/* Returns 1 on match, 0 on mismatch, -1 on missing/corrupt file */
int auth_verify_password(const char *data_dir, const char *password);
int auth_read_password(const char *prompt, char *buf, size_t size);
int auth_setup_password(const char *data_dir);
void auth_delay_after_failure(void);

#endif
