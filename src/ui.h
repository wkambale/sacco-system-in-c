#ifndef UI_H
#define UI_H

#include <stddef.h>

void ui_clear_screen(void);
int ui_read_line(char *buf, size_t size);
int ui_run_app(const char *data_dir);

#endif
