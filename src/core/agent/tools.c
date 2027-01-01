#include "tools.h"
#include <json-c/json.h>
#include "../utils.h"
#include "../config.h"
#include "sandbox.h"
#include <stdbool.h>
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/stat.h>

extern cfg config;
uint64_t mode = MODE_VIEW;

static const struct tool_t TOOLS[] = {
    {
        .name = "read_file",
        .description = "Read a text file from the local filesystem. Returns numbered lines.",
        .perm = PERM_VIEW,
        .fn = do_read_file,
        .params = {
            { "path",       "string",  "File path. ~ is expanded.", true },
            { "start_line", "integer", "First line (1-based, default 1)", false },
            { "end_line",   "integer", "Last line (0 = EOF)", false },
            { NULL, NULL, NULL, false }
        }
    },
    { NULL, NULL, 0, NULL, {{ NULL, NULL, NULL, false }}}
};

struct json_object* tools_schema() {
    struct json_object* root = json_object_new_array();
    for (int i = 0; i < (int)(sizeof(TOOLS) / sizeof(TOOLS[0])); i++) {
        if (!(mode & TOOLS[i].perm)) continue;
        struct json_object* tool = json_object_new_object();
        json_object_object_add(tool, "type", json_object_new_string("function"));

        struct json_object* func = json_object_new_object();
        json_object_object_add(func, "name", json_object_new_string(TOOLS[i].name));
        json_object_object_add(func, "description", json_object_new_string(TOOLS[i].description));

        struct json_object* parameters = json_object_new_object();
        json_object_object_add(parameters, "type", json_object_new_string("object"));
        struct json_object* prop = json_object_new_object();

        struct json_object* req = json_object_new_array();
        for (int j = 0; TOOLS[i].params[j].name != NULL; j++) {
            struct json_object* pt = json_object_new_object();
            json_object_object_add(pt, "type", json_object_new_string(TOOLS[i].params[j].type));
            json_object_object_add(pt, "description", json_object_new_string(TOOLS[i].params[j].description));

            if (TOOLS[i].params[j].required) json_object_array_add(req, json_object_new_string(TOOLS[i].params[j].name));
            json_object_object_add(prop, TOOLS[i].params[j].name, pt);
        }
        json_object_object_add(parameters, "properties", prop);
        json_object_object_add(parameters, "required", req);

        json_object_object_add(func, "parameters", parameters);
        json_object_object_add(tool, "function", func);
        json_object_array_add(root, tool);
    }
    return root;
}

char *tool_execute(const char *name, const char *raw_args) {
    if (!name || !*name) return strdup("[ERR]: Empty tool name");
    if (mode == MODE_CHAT) return strdup("[ERR]: Tools are disabled");

    struct json_object *args = (raw_args && *raw_args) ? json_tokener_parse(raw_args) : json_object_new_object();

    if (!args || !json_object_is_type(args, json_type_object)) {
        if (args) json_object_put(args);
        return strdup("[ERR]: Invalid JSON arguments");
    }

    char *result = NULL;
    for (size_t i = 0; i < (sizeof(TOOLS) / sizeof(TOOLS[0])); i++) {
        if (strcmp(TOOLS[i].name, name) == 0) {
            if (!(mode & TOOLS[i].perm)) {
                json_object_put(args);
                return strdup("[ERR]: Tool not allowed in current mode");
            }
            result = TOOLS[i].fn(args);
            break;
        }
    }

    json_object_put(args);
    if (result) {
        return result;
    } else {
        char* ret = strdup("[ERR]: Unknown tool. Allowed tools:\n");
        if (!ret) return NULL;

        size_t ret_len = strlen(ret);
        size_t ret_cap = ret_len + 1;

        for (size_t i = 0; i < (sizeof(TOOLS) / sizeof(TOOLS[0])); i++) {
            const char* name = TOOLS[i].name;
            const char* desc = TOOLS[i].description;
            if (!name || !desc) continue;

            size_t add_len = strlen(name) + strlen(desc) + 5;

            if (ret_len + add_len + 1 > ret_cap) {
                size_t newcap = ret_cap * 2;
                while (ret_len + add_len + 1 > newcap) newcap *= 2;
                char* p = realloc(ret, newcap);
                if (!p) {
                    free(ret);
                    return strdup("[ERR]: Unknown tool");
                }
                ret = p;
                ret_cap = newcap;
            }

            ret_len += snprintf(ret + ret_len, ret_cap - ret_len, "- %s: %s\n", name, desc);
        }
        return ret;    
    }
}

char* do_read_file(json_object* args) {
    if (!args) return strdup("[ERR]: Empty arguments");
    struct json_object* tmp;

    char path[4096];
    if (json_object_object_get_ex(args, "path", &tmp) && json_object_is_type(tmp, json_type_string)) {
        const char* raw_path = json_object_get_string(tmp);
        if (resolve(raw_path, path, sizeof(path)) != 0) return strdup("[ERR]: Failed to resolve the path");
    } else {
        return strdup("[ERR]: Missing path");
    }

    if (!sb_check(path, PERM_VIEW)) return strdup("[ERR]: Access denied: Path beyond the sandbox");

    struct stat st;
    if (stat(path, &st) == 0 && st.st_size > config.tool_read_max) {
        char buf[256];
        snprintf(buf, sizeof(buf), "[ERR]: File too large (%ld bytes, limit %d)", (long)st.st_size, config.tool_read_max);
        return strdup(buf);
    }

    int start_line;
    int end_line;
    start_line = (json_object_object_get_ex(args, "start_line", &tmp) && json_object_is_type(tmp, json_type_int)) ? json_object_get_int(tmp) : 1;
    end_line = (json_object_object_get_ex(args, "end_line", &tmp) && json_object_is_type(tmp, json_type_int)) ? json_object_get_int(tmp) : 0;

    FILE* f = fopen(path, "r");
    if (f == NULL) return strdup("[ERR]: Failed to open file");

    char probe[8192];
    size_t nread = fread(probe, 1, sizeof(probe), f);
    for (size_t i = 0; i < nread; i++) {
        if (probe[i] == '\0') {
            fclose(f);
            return strdup("[ERR]: Binary file detected");
        }
    }
    rewind(f);

    char* res = NULL;
    size_t res_len = 0, res_cap = 0;

    char* line = NULL;
    size_t line_cap = 0; int nline = 0;

    while (getline(&line, &line_cap, f) != -1) {
        nline++;
        if (nline < start_line) continue;
        if (end_line > 0 && nline > end_line) break;
   
        char num[32];
        int num_len = snprintf(num, sizeof(num), "%d: ", nline);
        size_t line_len = strlen(line);

        if (res_len + line_len + num_len + 1 >= res_cap) {
            size_t newcap = res_cap ? res_cap * 2 : 256;
            while (res_len + line_len + num_len + 1 >= newcap) newcap *= 2;
            char* p = realloc(res, newcap);
            if (!p) {
                free(res); free(line); fclose(f);
                return strdup("[ERR]: Out of memory");
            }
            res = p; res_cap = newcap;
        }

        if (res_len + num_len + line_len + 32 >= (size_t)config.tool_output_cap) {
            const char *trunc = "\n... [OUTPUT TRUNCATED] ...\n";
            size_t tlen = strlen(trunc);
            if (res_len + tlen < res_cap) {
                memcpy(res + res_len, trunc, tlen);
                res_len += tlen;
                res[res_len] = '\0';
            }
            break; 
        }
        memcpy(res + res_len, num, num_len);
        res_len += num_len;
        memcpy(res + res_len, line, line_len);
        res_len += line_len;
        res[res_len] = '\0';
    }
    free(line);
    fclose(f);
    return res ? res : strdup("");
}
