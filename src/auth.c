#if !defined(_WIN32)
#define _POSIX_C_SOURCE 200809L
#endif

#include "auth.h"

#include "auth_crypto.h"
#include "storage.h"
#include "ui.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#if defined(_WIN32)
#include <io.h>
#include <windows.h>
#else
#include <termios.h>
#include <unistd.h>
#endif

#define MIN_AUTH_ITERATIONS 10000u
#define MAX_AUTH_ITERATIONS 5000000u

int auth_password_exists(const char *data_dir)
{
    char path[512];
    FILE *fp;
    if (storage_join_path(path, sizeof(path), data_dir, PASSWORD_FILE_NAME) != 0)
        return 0;
    fp = fopen(path, "r");
    if (fp == NULL)
        return 0;
    (void)fclose(fp);
    return 1;
}

int auth_read_password(const char *prompt, char *buf, size_t size)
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
    rc = ui_read_line(buf, size);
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
    rc = ui_read_line(buf, size);
    if (restore)
    {
        tcsetattr(fileno(stdin), TCSANOW, &oldt);
        putchar('\n');
        fflush(stdout);
    }
#endif
    return rc;
}

void auth_delay_after_failure(void)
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

int auth_save_password(const char *data_dir, const char *password)
{
    char path[512];
    char tmp_path[512];
    uint8_t salt[AUTH_SALT_LEN];
    uint8_t hash[AUTH_SHA256_LEN];
    char salt_hex[AUTH_SALT_LEN * 2 + 1];
    char hash_hex[AUTH_SHA256_LEN * 2 + 1];
    FILE *fp = NULL;
    int lock_fd;
    int ok = -1;

    if (storage_join_path(path, sizeof(path), data_dir, PASSWORD_FILE_NAME) != 0)
        return -1;
    if (auth_random_bytes(salt, sizeof(salt)) != 0)
        return -1;
    auth_pbkdf2_hmac_sha256((const uint8_t *)password, strlen(password),
                            salt, sizeof(salt),
                            AUTH_DEFAULT_ITERATIONS,
                            hash, sizeof(hash));
    auth_bytes_to_hex(salt, sizeof(salt), salt_hex);
    auth_bytes_to_hex(hash, sizeof(hash), hash_hex);

    lock_fd = storage_acquire_lock(data_dir);
    if (lock_fd >= 0)
    {
        fp = storage_open_temp(data_dir, "password.tmp", tmp_path, sizeof(tmp_path));
        if (fp != NULL)
        {
            if (fprintf(fp, "v1:%u:%s:%s\n", AUTH_DEFAULT_ITERATIONS, salt_hex, hash_hex) < 0)
                storage_abort_temp(fp, tmp_path);
            else if (storage_commit_temp(fp, tmp_path, path) == 0)
                ok = 0;
        }
        storage_release_lock(lock_fd);
    }

    auth_secure_zero(salt, sizeof(salt));
    auth_secure_zero(hash, sizeof(hash));
    auth_secure_zero(salt_hex, sizeof(salt_hex));
    auth_secure_zero(hash_hex, sizeof(hash_hex));
    return ok;
}

int auth_verify_password(const char *data_dir, const char *password)
{
    char path[512];
    char line[256];
    uint8_t salt[AUTH_SALT_LEN];
    uint8_t stored[AUTH_SHA256_LEN];
    uint8_t derived[AUTH_SHA256_LEN];
    FILE *fp;
    size_t len;
    int result = -1;

    memset(salt, 0, sizeof(salt));
    memset(stored, 0, sizeof(stored));
    memset(derived, 0, sizeof(derived));

    if (storage_join_path(path, sizeof(path), data_dir, PASSWORD_FILE_NAME) != 0)
        return -1;
    fp = fopen(path, "r");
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
        char *p1;
        char *p2;
        char *p3;
        char *end = NULL;
        unsigned long iter_ul;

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
            break;
        if (auth_hex_to_bytes(p2, salt, sizeof(salt)) != 0 ||
            auth_hex_to_bytes(p3, stored, sizeof(stored)) != 0)
            break;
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

int auth_setup_password(const char *data_dir)
{
    char p1[MAX_PASSWORD_LEN + 1];
    char p2[MAX_PASSWORD_LEN + 1];
    int ok = -1;

    for (int attempt = 0; attempt < MAX_LOGIN_ATTEMPTS; attempt++)
    {
        int rc1 = auth_read_password("\nEnter new password (minimum 8 characters): ", p1, sizeof(p1));
        if (rc1 == -1)
            break;
        if (rc1 != 0 || strlen(p1) < MIN_PASSWORD_LEN)
        {
            printf("\nPassword must be between %d and %d characters.\n",
                   MIN_PASSWORD_LEN, MAX_PASSWORD_LEN);
            auth_secure_zero(p1, sizeof(p1));
            continue;
        }
        int rc2 = auth_read_password("Confirm new password: ", p2, sizeof(p2));
        if (rc2 == -1)
            break;
        if (rc2 != 0 || strcmp(p1, p2) != 0)
        {
            printf("\nPasswords do not match. Please try again.\n");
            auth_secure_zero(p1, sizeof(p1));
            auth_secure_zero(p2, sizeof(p2));
            continue;
        }
        if (auth_save_password(data_dir, p1) == 0)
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
