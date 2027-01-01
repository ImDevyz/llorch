#pragma once
#include <stdint.h>
#include <json-c/json.h>
#include <stdbool.h>

typedef enum tool_perm {
    PERM_VIEW = 1 << 0,
    PERM_INTERACT = 1 << 1,
    PERM_DELEGATE = 1 << 2,
} tool_perm;

#define MODE_CHAT 0
#define MODE_VIEW (PERM_VIEW)
#define MODE_AGENT (PERM_VIEW | PERM_INTERACT)
#define MODE_ORCH (PERM_VIEW | PERM_DELEGATE)

extern uint64_t mode;

struct tool_param {
    const char *name;
    const char *type;
    const char *description;
    bool required;
};

struct tool_t {
    const char *name;
    const char *description;
    enum tool_perm perm;
    char *(*fn)(struct json_object *args);
    struct tool_param params[6];
};

char *tool_execute(const char *name, const char *raw_args);
struct json_object* tools_schema();

char* do_read_file(json_object* args);
char* do_list_dir(json_object* args);
