#pragma once
#include "../core/utils.h"

#define COLOR_USER    "\033[1;36m"
#define COLOR_MODEL   "\033[1;37m"
#define COLOR_SYSHDR  "\033[1;33m"
#define COLOR_ERROR   "\033[1;31m"
#define COLOR_RESET   "\033[0m"
#define COLOR_THINK   "\033[90m"
#define COLOR_SYSMSG  "\033[38;5;109m"

struct cmd {
    const char *name;
    sc (*handler)(char *args);
    const char *help;
    const char *dir;
    const char *ext;
};

extern const struct cmd cmds[];

void ui_start();
void print_box();
