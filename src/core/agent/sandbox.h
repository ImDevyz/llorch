#pragma once
#include <stdbool.h>
#include "tools.h"
#include "../utils.h"

void sb_init(const char *workdir);
sc sandbox(char* args);
bool sb_check(const char *abs_path, tool_perm need);

typedef struct {
    char     *path;
    tool_perm perms;
    bool      allow;
} sb_rule_t;
