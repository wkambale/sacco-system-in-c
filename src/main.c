#if !defined(_WIN32)
#define _POSIX_C_SOURCE 200809L
#endif

#include "audit.h"
#include "auth.h"
#include "auth_crypto.h"
#include "ui.h"

#include <errno.h>
#include <stdio.h>
#include <string.h>

#if defined(_WIN32)
#include <direct.h>
#else
#include <sys/stat.h>
#endif

#define APP_VERSION "2.0.0"

static void print_usage(const char *prog) {
  printf("Karugutu Sacco Account Management System\n\n");
  printf("Usage: %s [options]\n\n", prog);
  printf("Options:\n");
  printf("  -h, --help            Show this help message and exit\n");
  printf("  -v, --version         Show version information and exit\n");
  printf(
      "      --data-dir <dir>  Store data files in the specified directory\n");
}

static int ensure_data_dir(const char *dir) {
  if (dir == NULL || dir[0] == '\0')
    return -1;
  if (strcmp(dir, ".") == 0)
    return 0;
#if defined(_WIN32)
  if (_mkdir(dir) == 0 || errno == EEXIST)
    return 0;
  return -1;
#else
  struct stat st;
  if (stat(dir, &st) == 0) {
    if (!S_ISDIR(st.st_mode))
      return -1;
    return 0;
  }
  if (mkdir(dir, S_IRWXU) != 0)
    return -1;
  (void)chmod(dir, S_IRWXU);
  return 0;
#endif
}

int main(int argc, char **argv) {
  const char *data_dir = ".";
  char pass[MAX_PASSWORD_LEN + 1];

  for (int i = 1; i < argc; i++) {
    if (strcmp(argv[i], "--help") == 0 || strcmp(argv[i], "-h") == 0) {
      print_usage(argv[0]);
      return 0;
    }
    if (strcmp(argv[i], "--version") == 0 || strcmp(argv[i], "-v") == 0) {
      printf("Karugutu Sacco account management system version %s\n",
             APP_VERSION);
      return 0;
    }
    if (strcmp(argv[i], "--data-dir") == 0) {
      if (i + 1 >= argc || argv[i + 1][0] == '\0') {
        fprintf(stderr, "Missing directory argument for --data-dir.\n");
        return 2;
      }
      data_dir = argv[++i];
      continue;
    }
    fprintf(stderr, "Unknown option: %s. Run with --help for usage.\n",
            argv[i]);
    return 2;
  }

#if !defined(_WIN32)
  (void)umask(S_IRWXG | S_IRWXO);
#endif

  if (ensure_data_dir(data_dir) != 0) {
    fprintf(stderr, "Unable to access or create data directory: %s\n",
            data_dir);
    return 1;
  }

  printf("\nWelcome to Karugutu Sacco\n");
  if (!auth_password_exists(data_dir)) {
    printf("First-time setup: create a system password.\n");
    if (auth_setup_password(data_dir) != 0) {
      fprintf(stderr, "Setup cancelled or failed.\n");
      return 1;
    }
    audit_log_event(data_dir, "password_setup", -1, "ok");
    return ui_run_app(data_dir);
  }

  for (int attempt = 1; attempt <= MAX_LOGIN_ATTEMPTS; attempt++) {
    int rc =
        auth_read_password("\nEnter password to login: ", pass, sizeof(pass));
    if (rc == -1) {
      auth_secure_zero(pass, sizeof(pass));
      return 1;
    }
    int ok = (rc == 0) ? auth_verify_password(data_dir, pass) : 0;
    auth_secure_zero(pass, sizeof(pass));

    if (ok == 1) {
      audit_log_event(data_dir, "login_ok", -1, "ok");
      return ui_run_app(data_dir);
    }
    if (ok == -1) {
      fprintf(stderr, "\nPassword file is missing or unreadable.\n");
      return 1;
    }
    audit_log_event(data_dir, "login_fail", -1, "wrong_password");
    printf("\nWrong password (%d of %d).\n", attempt, MAX_LOGIN_ATTEMPTS);
    if (attempt < MAX_LOGIN_ATTEMPTS)
      auth_delay_after_failure();
  }

  audit_log_event(data_dir, "login_lockout", -1, "max_attempts");
  printf("\nToo many failed attempts. Exiting.\n");
  return 1;
}
