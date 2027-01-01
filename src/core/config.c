#include "config.h"
#include "utils.h"
#include "json-c/json.h"
#include <string.h>
#include <stdio.h>
#include <sys/stat.h>

cfg config = {
    .cfgdir = "~/.config/llorch",
    .models_dir = "~/.local/share/llorch/Models",
    .chats_dir = "~/.local/share/llorch/Chats",
    .server_url = "",
    .api_key = "",
    .port = 8080,
    .n_ctx = 16384,
    .reserve = 2048,
    .server_flags = NULL,
    .default_sysprompt = "You are useful local LLM on user's PC",
    .flags_count = 0,
    .server_url_explicit = false,
    .max_tool_iters = 100,
    .max_parallel_tools = 4,
    .tool_output_cap = 32768,
    .tool_read_max = 1048576,
    .tool_search_max_files = 2000,
    .tool_deny = NULL,
    .deny_count = 0
};

bool cfgload() {
    char path[4096];
    if (resolve("~/.config/llorch/config.json", path, sizeof(path)) != 0) return false;

    struct json_object *root = json_object_from_file(path);
    if (!root) {
        char rootdir[4096];
        if (resolve("~/.config/llorch", rootdir, sizeof(rootdir)) != 0) return false;
        mkdir_p(rootdir);

        struct stat st;
        if (stat(rootdir, &st) != 0 || !S_ISDIR(st.st_mode)) return false;

        FILE* cfgfile = fopen(path, "w");
        if (!cfgfile) return false;
        fprintf(cfgfile,
                "{\n"
                "  \"models_dir\": \"%s\",\n"
                "  \"chats_dir\": \"%s\",\n"
                "  \"server_url\": \"\",\n"
                "  \"api_key\": \"\",\n"
                "  \"port\": %d,\n"
                "  \"n_ctx\": %d,\n"
                "  \"reserve\": %d,\n"
                "  \"server_flags\": [],\n"
                "  \"default_sysprompt\": \"%s\",\n"
                "  \"max_tool_iters\": %d,\n"
                "  \"max_parallel_tools\": %d,\n"
                "  \"tool_output_cap\": %d,\n"
                "  \"tool_read_max\": %d,\n"
                "  \"tool_search_max_files\": %d,\n"
                "  \"tool_deny\": [\"~/.password-store\"]\n"
                "}\n", config.models_dir, config.chats_dir, config.port, config.n_ctx, config.reserve, config.default_sysprompt,
                config.max_tool_iters, config.max_parallel_tools, config.tool_output_cap, config.tool_read_max, config.tool_search_max_files);
        fclose(cfgfile);
        return cfgload();
    }

    struct json_object *j;
    if (json_object_object_get_ex(root, "port", &j) && json_object_is_type(j, json_type_int)) config.port = json_object_get_int(j);
    if (json_object_object_get_ex(root, "n_ctx", &j) && json_object_is_type(j, json_type_int)) config.n_ctx = json_object_get_int(j);
    if (json_object_object_get_ex(root, "reserve", &j) && json_object_is_type(j, json_type_int)) config.reserve = json_object_get_int(j);
    const char *ds = config.default_sysprompt;
    const char *ak = config.api_key;
    if (json_object_object_get_ex(root, "default_sysprompt", &j) && json_object_is_type(j, json_type_string)) ds = json_object_get_string(j);
    if (json_object_object_get_ex(root, "api_key", &j) && json_object_is_type(j, json_type_string)) ak = json_object_get_string(j);
    config.default_sysprompt = strdup(ds);
    config.api_key = strdup(ak);
    if (json_object_object_get_ex(root, "models_dir", &j) && json_object_is_type(j, json_type_string)) {
        if (resolve(json_object_get_string(j), config.models_dir, sizeof(config.models_dir)) != 0) return false;
        mkdir_p(config.models_dir);
    }
    if (json_object_object_get_ex(root, "chats_dir", &j) && json_object_is_type(j, json_type_string)) {
        if (resolve(json_object_get_string(j), config.chats_dir, sizeof(config.chats_dir)) != 0) return false;
        mkdir_p(config.chats_dir);
    }
    if (json_object_object_get_ex(root, "server_flags", &j) && json_object_is_type(j, json_type_array)) {
        int n = json_object_array_length(j);
        config.server_flags = calloc(n + 1, sizeof(char*));
        if (config.server_flags) {
            for (int i = 0; i < n; i++) {
                struct json_object *s = json_object_array_get_idx(j, i);
                if (json_object_is_type(s, json_type_string))
                    config.server_flags[config.flags_count++] = strdup(json_object_get_string(s));
            }
        }
    }
    if (json_object_object_get_ex(root, "server_url", &j) && json_object_is_type(j, json_type_string) && json_object_get_string_len(j) > 0) {
        config.server_url = strdup(json_object_get_string(j));
        config.server_url_explicit = true;
    } else {
        char buf[64];
        snprintf(buf, sizeof(buf), "http://127.0.0.1:%d", config.port);
        config.server_url = strdup(buf);
    }
    if (json_object_object_get_ex(root, "max_tool_iters", &j) && json_object_is_type(j, json_type_int)) {
        int v = json_object_get_int(j);
        config.max_tool_iters = v > 0 ? v : config.max_tool_iters;
    }
    if (json_object_object_get_ex(root, "max_parallel_tools", &j) && json_object_is_type(j, json_type_int)) {
        int v = json_object_get_int(j);
        config.max_parallel_tools = v > 0 ? v : config.max_parallel_tools;
    }
    if (json_object_object_get_ex(root, "tool_output_cap", &j) && json_object_is_type(j, json_type_int)) {
        int v = json_object_get_int(j);
        config.tool_output_cap = v;
    }
    if (json_object_object_get_ex(root, "tool_read_max", &j) && json_object_is_type(j, json_type_int)) {
        int v = json_object_get_int(j);
        config.tool_read_max = v;
    }
    if (json_object_object_get_ex(root, "tool_search_max_files", &j) && json_object_is_type(j, json_type_int)) {
        int v = json_object_get_int(j);
        config.tool_search_max_files = v > 0 ? v : config.tool_search_max_files;
    }
    if (json_object_object_get_ex(root, "tool_deny", &j) && json_object_is_type(j, json_type_array)) {
        int n = json_object_array_length(j);
        config.tool_deny = calloc(n + 1, sizeof(char *));
        if (config.tool_deny) {
            for (int i = 0; i < n; i++) {
                struct json_object *s = json_object_array_get_idx(j, i);
                if (json_object_is_type(s, json_type_string))
                    config.tool_deny[config.deny_count++] = strdup(json_object_get_string(s));
            }
        }
    }


    json_object_put(root);
    return true;
}

void cfgfree(cfg* c) {
    if (!c) return;

    if (c->server_flags != NULL) {
        for (int i = 0; i < c->flags_count; i++) {
            free(c->server_flags[i]);
        }
        free(c->server_flags);

        c->server_flags = NULL;
        c->flags_count = 0;
    }
    free(c->server_url);   c->server_url = NULL;
    free(c->api_key);      c->api_key = NULL;
    free(c->default_sysprompt); c->default_sysprompt = NULL;

    if (c->tool_deny) {
        for (int i = 0; i < c->deny_count; i++) free(c->tool_deny[i]);
        free(c->tool_deny);
        c->tool_deny = NULL;
        c->deny_count = 0;
    }
}
