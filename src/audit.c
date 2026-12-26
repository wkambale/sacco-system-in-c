#if !defined(_WIN32)
#define _POSIX_C_SOURCE 200809L
#endif

#include "audit.h"

#include "storage.h"

#include <fcntl.h>
#include <stdio.h>
#include <time.h>

#if !defined(_WIN32)
#include <sys/stat.h>
#include <unistd.h>
#endif

void audit_log_event(const char *data_dir, const char *action, int64_t acc_no, const char *detail)
{
    char path[512];
    time_t now = time(NULL);
    struct tm utc_tm;
    char ts[32];
    FILE *fp = NULL;

    if (storage_join_path(path, sizeof(path), data_dir, "audit.log") != 0)
        return;

#if defined(_WIN32)
    if (gmtime_s(&utc_tm, &now) != 0 ||
        strftime(ts, sizeof(ts), "%Y-%m-%dT%H:%M:%SZ", &utc_tm) == 0)
        snprintf(ts, sizeof(ts), "unknown");
    fp = fopen(path, "a");
#else
    if (gmtime_r(&now, &utc_tm) == NULL ||
        strftime(ts, sizeof(ts), "%Y-%m-%dT%H:%M:%SZ", &utc_tm) == 0)
        snprintf(ts, sizeof(ts), "unknown");
    {
        int fd = open(path, O_WRONLY | O_CREAT | O_APPEND, S_IRUSR | S_IWUSR);
        if (fd >= 0)
        {
            (void)fchmod(fd, S_IRUSR | S_IWUSR);
            fp = fdopen(fd, "a");
            if (fp == NULL)
                close(fd);
        }
    }
#endif
    if (fp == NULL)
        return;
    if (acc_no >= 0)
        (void)fprintf(fp, "%s action=%s account=%lld detail=%s\n", ts, action, (long long)acc_no, detail);
    else
        (void)fprintf(fp, "%s action=%s account=- detail=%s\n", ts, action, detail);
    (void)fflush(fp);
#if !defined(_WIN32)
    (void)fsync(fileno(fp));
#endif
    (void)fclose(fp);
}
