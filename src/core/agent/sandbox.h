#pragma once
#include <stdbool.h>
#include "tools.h"
#include "../utils.h"

sc sandbox(char* args);
bool sb_check(const char *abs_path, tool_perm need);
void save_rules();
void load_rules();

typedef struct {
    char     *path;
    tool_perm perms;
    bool      allow;
} sb_rule_t;
