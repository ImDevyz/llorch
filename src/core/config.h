#pragma once
#include <stdbool.h>
#include "sandbox.h"

typedef struct {
    char cfgdir[4096];
    char models_dir[4096];
    char chats_dir[4096];
    char* server_url;
    char* api_key;
    int  port;
    int  n_ctx;
    int  reserve;
    char** server_flags;
    char* default_sysprompt;
    int  flags_count;
    bool server_url_explicit;

    int   max_tool_iters;
    int   max_parallel_tools;
    int   tool_output_cap;
    int   tool_read_max;
    int   tool_search_max_files;
    char** tool_deny;
    int   deny_count;

    int default_rules_count;
    sb_rules_t default_rules;
} cfg;

bool cfgload(void);
void cfgfree(cfg* config);
