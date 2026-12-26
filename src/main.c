#if !defined(_WIN32)
#define _POSIX_C_SOURCE 200809L
#endif

#include "audit.h"
#include "auth.h"
#include "auth_crypto.h"
#include "ui.h"

#include <stdio.h>

#if !defined(_WIN32)
#include <sys/stat.h>
#endif

int main(void)
{
    const char *data_dir = ".";
    char pass[MAX_PASSWORD_LEN + 1];

#if !defined(_WIN32)
    (void)umask(S_IRWXG | S_IRWXO);
#endif

    printf("\n\n\t\t Welcome to Karugutu Sacco\n\n");
    if (!auth_password_exists(data_dir))
    {
        printf("\tFirst-time setup: create a system password.\n");
        if (auth_setup_password(data_dir) != 0)
        {
            fprintf(stderr, "Setup cancelled or failed.\n");
            return 1;
        }
        audit_log_event(data_dir, "password_setup", -1, "ok");
        ui_clear_screen();
        return ui_run_app(data_dir);
    }

    for (int attempt = 1; attempt <= MAX_LOGIN_ATTEMPTS; attempt++)
    {
        int rc = auth_read_password("\n\t\t Enter password to login: ", pass, sizeof(pass));
        if (rc == -1)
        {
            auth_secure_zero(pass, sizeof(pass));
            return 1;
        }
        int ok = (rc == 0) ? auth_verify_password(data_dir, pass) : 0;
        auth_secure_zero(pass, sizeof(pass));

        if (ok == 1)
        {
            audit_log_event(data_dir, "login_ok", -1, "ok");
            ui_clear_screen();
            return ui_run_app(data_dir);
        }
        if (ok == -1)
        {
            fprintf(stderr, "\nPassword file is missing or unreadable.\n");
            return 1;
        }
        audit_log_event(data_dir, "login_fail", -1, "wrong_password");
        printf("\n\t\tWrong password (%d of %d).\n", attempt, MAX_LOGIN_ATTEMPTS);
        if (attempt < MAX_LOGIN_ATTEMPTS)
            auth_delay_after_failure();
    }

    audit_log_event(data_dir, "login_lockout", -1, "max_attempts");
    printf("\n\t\tToo many failed attempts. Exiting.\n");
    return 1;
}
