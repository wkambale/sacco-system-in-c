#ifndef STORAGE_H
#define STORAGE_H

#include "account.h"

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

#define RECORD_FILE_NAME "record.dat"
#define LOCK_FILE_NAME "sacco.lock"
#define PASSWORD_FILE_NAME "password.dat"
#define EXPORT_FILE_NAME "accounts_export.csv"
#define RECORD_HEADER_V1 "sacco_db_v1"
#define RECORD_HEADER "sacco_db_v2"

int storage_join_path(char *out, size_t size, const char *dir, const char *name);
uint32_t storage_crc32(const char *data, size_t len);

int storage_acquire_lock(const char *data_dir);
void storage_release_lock(int fd);

FILE *storage_open_temp(const char *data_dir, const char *prefix, char *tmp_path, size_t path_size);
void storage_abort_temp(FILE *fp, const char *tmp_path);
int storage_commit_temp(FILE *fp, const char *tmp_path, const char *target_path);

/* Returns 0 on success (including missing/empty file), -1 on invalid header or I/O error */
int storage_load_accounts(const char *data_dir, AccountList *list, size_t *corrupt_count);
int storage_save_accounts(const char *data_dir, const AccountList *list);
int storage_export_csv(const char *data_dir, const AccountList *list, char *out_path, size_t out_size);

#endif
