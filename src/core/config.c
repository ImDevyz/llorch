#include "config.h"
#include "utils.h"
#include "json-c/json.h"
#include <string.h>
#include <stdio.h>
#include <unistd.h>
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
    .sandbox_rules = NULL,
    .sandbox_rules_count = 0
};

bool cfgload() {
    char tmp[4096], path[4096];
    if (resolve(config.cfgdir, tmp, sizeof(tmp)) != 0) return false;
    snprintf(config.cfgdir, sizeof(config.cfgdir), "%s", tmp);
    if (snprintf(path, sizeof(path), "%s/config.json", config.cfgdir) >= (int)sizeof(path)) return false;

    struct json_object *root = json_object_from_file(path);
    if (!root) {
        if (access(path, F_OK) == 0) return false;

        mkdir_p(config.cfgdir);

        struct stat st;
        if (stat(config.cfgdir, &st) != 0 || !S_ISDIR(st.st_mode)) return false;

        FILE* cfgfile = fopen(path, "w");
        if (!cfgfile) return false;
        fprintf(cfgfile, "{}\n");
        fclose(cfgfile);
        return cfgload();
    }

    bool dirty = false;
    struct json_object *j;

    if (json_object_object_get_ex(root, "port", &j) && json_object_is_type(j, json_type_int)) {
        config.port = json_object_get_int(j);
    } else {
        json_object_object_add(root, "port", json_object_new_int(config.port));
        dirty = true;
    }

    if (json_object_object_get_ex(root, "n_ctx", &j) && json_object_is_type(j, json_type_int)) {
        config.n_ctx = json_object_get_int(j);
    } else {
        json_object_object_add(root, "n_ctx", json_object_new_int(config.n_ctx));
        dirty = true;
    }

    if (json_object_object_get_ex(root, "reserve", &j) && json_object_is_type(j, json_type_int)) {
        config.reserve = json_object_get_int(j);
    } else {
        json_object_object_add(root, "reserve", json_object_new_int(config.reserve));
        dirty = true;
    }

    const char *ds = config.default_sysprompt;
    if (json_object_object_get_ex(root, "default_sysprompt", &j) && json_object_is_type(j, json_type_string)) {
        ds = json_object_get_string(j);
    } else {
        json_object_object_add(root, "default_sysprompt", json_object_new_string(ds));
        dirty = true;
    }
    config.default_sysprompt = strdup(ds);

    const char *ak = config.api_key;
    if (json_object_object_get_ex(root, "api_key", &j) && json_object_is_type(j, json_type_string)) {
        ak = json_object_get_string(j);
    } else {
        json_object_object_add(root, "api_key", json_object_new_string(ak));
        dirty = true;
    }
    config.api_key = strdup(ak);

    const char *mdir = config.models_dir;
    if (json_object_object_get_ex(root, "models_dir", &j) && json_object_is_type(j, json_type_string)) {
        mdir = json_object_get_string(j);
    } else {
        json_object_object_add(root, "models_dir", json_object_new_string(mdir));
        dirty = true;
    }
    if (resolve(mdir, config.models_dir, sizeof(config.models_dir)) != 0) {
        json_object_put(root);
        return false;
    }
    mkdir_p(config.models_dir);

    const char *cdir = config.chats_dir;
    if (json_object_object_get_ex(root, "chats_dir", &j) && json_object_is_type(j, json_type_string)) {
        cdir = json_object_get_string(j);
    } else {
        json_object_object_add(root, "chats_dir", json_object_new_string(cdir));
        dirty = true;
    }
    if (resolve(cdir, config.chats_dir, sizeof(config.chats_dir)) != 0) {
        json_object_put(root);
        return false;
    }
    mkdir_p(config.chats_dir);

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
    } else {
        json_object_object_add(root, "server_flags", json_object_new_array());
        dirty = true;
    }

    if (json_object_object_get_ex(root, "server_url", &j) && json_object_is_type(j, json_type_string)) {
        if (json_object_get_string_len(j) > 0) {
            config.server_url = strdup(json_object_get_string(j));
            config.server_url_explicit = true;
        } else {
            char buf[64];
            snprintf(buf, sizeof(buf), "http://127.0.0.1:%d", config.port);
            config.server_url = strdup(buf);
            config.server_url_explicit = false;
        }
    } else {
        char buf[64];
        snprintf(buf, sizeof(buf), "http://127.0.0.1:%d", config.port);
        config.server_url = strdup(buf);
        config.server_url_explicit = false;
        json_object_object_add(root, "server_url", json_object_new_string(""));
        dirty = true;
    }

    if (json_object_object_get_ex(root, "max_tool_iters", &j) && json_object_is_type(j, json_type_int)) {
        int v = json_object_get_int(j);
        config.max_tool_iters = v > 0 ? v : config.max_tool_iters;
    } else {
        json_object_object_add(root, "max_tool_iters", json_object_new_int(config.max_tool_iters));
        dirty = true;
    }

    if (json_object_object_get_ex(root, "max_parallel_tools", &j) && json_object_is_type(j, json_type_int)) {
        int v = json_object_get_int(j);
        config.max_parallel_tools = v > 0 ? v : config.max_parallel_tools;
    } else {
        json_object_object_add(root, "max_parallel_tools", json_object_new_int(config.max_parallel_tools));
        dirty = true;
    }

    if (json_object_object_get_ex(root, "tool_output_cap", &j) && json_object_is_type(j, json_type_int)) {
        config.tool_output_cap = json_object_get_int(j);
    } else {
        json_object_object_add(root, "tool_output_cap", json_object_new_int(config.tool_output_cap));
        dirty = true;
    }

    if (json_object_object_get_ex(root, "tool_read_max", &j) && json_object_is_type(j, json_type_int)) {
        config.tool_read_max = json_object_get_int(j);
    } else {
        json_object_object_add(root, "tool_read_max", json_object_new_int(config.tool_read_max));
        dirty = true;
    }

    if (json_object_object_get_ex(root, "tool_search_max_files", &j) && json_object_is_type(j, json_type_int)) {
        int v = json_object_get_int(j);
        config.tool_search_max_files = v > 0 ? v : config.tool_search_max_files;
    } else {
        json_object_object_add(root, "tool_search_max_files", json_object_new_int(config.tool_search_max_files));
        dirty = true;
    }

    if (json_object_object_get_ex(root, "sandbox_rules", &j) && json_object_is_type(j, json_type_array)) {
        int n = json_object_array_length(j);
        config.sandbox_rules = calloc(n, sizeof(sb_rule_t));
        if (config.sandbox_rules) {
            for (int i = 0; i < n; i++) {
                struct json_object *rule = json_object_array_get_idx(j, i);
                struct json_object *jpath, *jperms, *jallow;
                if (!json_object_object_get_ex(rule, "path", &jpath) ||
                    !json_object_object_get_ex(rule, "perms", &jperms) ||
                    !json_object_object_get_ex(rule, "allow", &jallow)) continue;

                char resolved[4096];
                if (resolve(json_object_get_string(jpath), resolved, sizeof(resolved)) != 0) {
                    continue;
                }

                config.sandbox_rules[config.sandbox_rules_count].path = strdup(resolved);

                const char *perms_str = json_object_get_string(jperms);
                int perms = 0;
                if (!strcmp(perms_str, "all")) {
                    perms = PERM_VIEW | PERM_INTERACT;
                } else {
                    if (strstr(perms_str, "view"))     perms |= PERM_VIEW;
                    if (strstr(perms_str, "interact")) perms |= PERM_INTERACT;
                }
                config.sandbox_rules[config.sandbox_rules_count].perms = perms;

                config.sandbox_rules[config.sandbox_rules_count].allow = json_object_get_boolean(jallow);
                config.sandbox_rules_count++;
            }
        }
    } else {
        struct json_object *arr = json_object_new_array();

        struct json_object *r1 = json_object_new_object();
        json_object_object_add(r1, "path", json_object_new_string("~/.cache/llorch"));
        json_object_object_add(r1, "perms", json_object_new_string("all"));
        json_object_object_add(r1, "allow", json_object_new_boolean(true));
        json_object_array_add(arr, r1);

        struct json_object *r2 = json_object_new_object();
        json_object_object_add(r2, "path", json_object_new_string("~/.ssh"));
        json_object_object_add(r2, "perms", json_object_new_string("all"));
        json_object_object_add(r2, "allow", json_object_new_boolean(false));
        json_object_array_add(arr, r2);

        struct json_object *r3 = json_object_new_object();
        json_object_object_add(r3, "path", json_object_new_string("~/.gitconfig"));
        json_object_object_add(r3, "perms", json_object_new_string("all"));
        json_object_object_add(r3, "allow", json_object_new_boolean(false));
        json_object_array_add(arr, r3);

        json_object_object_add(root, "sandbox_rules", arr);
        dirty = true;

        config.sandbox_rules = calloc(3, sizeof(sb_rule_t));
        if (config.sandbox_rules) {
            char cache[4096], ssh[4096], gitconfig[4096];
            
            if (resolve("~/.cache/llorch", cache, sizeof(cache)) == 0) {
                config.sandbox_rules[0].path = strdup(cache);
                config.sandbox_rules[0].perms = PERM_VIEW | PERM_INTERACT;
                config.sandbox_rules[0].allow = true;
            }
            
            if (resolve("~/.ssh", ssh, sizeof(ssh)) == 0) {
                config.sandbox_rules[1].path = strdup(ssh);
                config.sandbox_rules[1].perms = PERM_VIEW | PERM_INTERACT;
                config.sandbox_rules[1].allow = false;
            }
            
            if (resolve("~/.gitconfig", gitconfig, sizeof(gitconfig)) == 0) {
                config.sandbox_rules[2].path = strdup(gitconfig);
                config.sandbox_rules[2].perms = PERM_VIEW | PERM_INTERACT;
                config.sandbox_rules[2].allow = false;
            }

            config.sandbox_rules_count = 3;
        }
    }

    if (dirty) {
        json_object_to_file_ext(path, root, JSON_C_TO_STRING_PRETTY | JSON_C_TO_STRING_NOSLASHESCAPE);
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

    if (c->sandbox_rules) {
        for (int i = 0; i < c->sandbox_rules_count; i++) {
            free(c->sandbox_rules[i].path);
        }
        free(c->sandbox_rules);
        c->sandbox_rules = NULL;
        c->sandbox_rules_count = 0;
    }
}
