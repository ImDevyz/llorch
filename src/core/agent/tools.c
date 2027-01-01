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
#include <dirent.h>
#include <unistd.h>

extern cfg config;
uint64_t mode = MODE_VIEW;

static const struct tool_t TOOLS[] = {
    {
        .name = "read_file",
        .description = "Read a text file from the local filesystem. Returns numbered lines",
        .perm = PERM_VIEW,
        .fn = do_read_file,
        .params = {
            { "path", "string",  "File path. ~ is expanded", true },
            { "start_line", "integer", "First line (1-based, default 1)", false },
            { "end_line", "integer", "Last line (0 = EOF)", false },
            { NULL, NULL, NULL, false }
        }
    },
    {
        .name = "list_dir",
        .description = "List directory contents. Returns [DIR] and [FILE] entries",
        .perm = PERM_VIEW,
        .fn = do_list_dir,
        .params = {
            { "path", "string", "Directory path. ~ expanded", true },
            { "depth", "integer", "Max recursion depth (0 = current only, 2 by default)", false },
            { "show_hidden", "boolean", "Show hidden files (starting with .)", false },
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


char* do_list_dir(json_object* args) {
    if (!args) return strdup("[ERR]: Empty arguments");
    
    char path[4096];
    struct json_object *tmp;
    if (json_object_object_get_ex(args, "path", &tmp) && json_object_is_type(tmp, json_type_string)) {
        if (resolve(json_object_get_string(tmp), path, sizeof(path)) != 0) {
            return strdup("[ERR]: Cannot resolve path");
        }
    } else {
        if (!getcwd(path, sizeof(path))) {
            return strdup("[ERR]: Cannot get current directory");
        }
    }
    
    int depth = 0;
    if (json_object_object_get_ex(args, "depth", &tmp) && json_object_is_type(tmp, json_type_int)) {
        depth = json_object_get_int(tmp);
        if (depth < 0) depth = 0;
    }
    
    bool show_hidden = false;
    if (json_object_object_get_ex(args, "show_hidden", &tmp) && json_object_is_type(tmp, json_type_boolean)) {
        show_hidden = json_object_get_boolean(tmp);
    }
    
    if (!sb_check(path, PERM_VIEW)) {
        return strdup("[ERR]: Access denied by sandbox");
    }
    
    DIR *dir = opendir(path);
    if (!dir) {
        return strdup("[ERR]: Cannot open directory");
    }
    
    char *result = NULL;
    size_t result_len = 0, result_cap = 0;
    
    struct dirent *entry;
    while ((entry = readdir(dir)) != NULL) {
        const char *name = entry->d_name;
        
        if (!strcmp(name, ".") || !strcmp(name, "..")) continue;
        if (!show_hidden && name[0] == '.') continue;
        
        char full_path[4096];
        snprintf(full_path, sizeof(full_path), "%s/%s", path, name);
        
        struct stat st;
        if (stat(full_path, &st) != 0) continue;
        
        char line[4200];
        if (S_ISDIR(st.st_mode)) {
            snprintf(line, sizeof(line), "[DIR]  %s/", name);
        } else {
            snprintf(line, sizeof(line), "[FILE] %s", name);
        }
        
        {
            size_t line_len = strlen(line);
            size_t need_nl = (result_len > 0) ? 1 : 0; // Добавляем '\n', если это не первая запись
            if (result_len + need_nl + line_len + 1 > result_cap) {
                size_t new_cap = result_cap ? result_cap * 2 : 4096;
                while (new_cap < result_len + need_nl + line_len + 1) {
                    new_cap *= 2;
                }
                char *new_buf = realloc(result, new_cap);
                if (!new_buf) {
                    free(result);
                    closedir(dir);
                    return strdup("[ERR]: Out of memory");
                }
                result = new_buf;
                result_cap = new_cap;
            }
            if (need_nl) result[result_len++] = '\n';
            memcpy(result + result_len, line, line_len + 1);
            result_len += line_len;
        }
        
        if (S_ISDIR(st.st_mode) && depth > 0) {
            json_object *sub_args = json_object_new_object();
            json_object_object_add(sub_args, "path", json_object_new_string(full_path));
            json_object_object_add(sub_args, "depth", json_object_new_int(depth - 1));
            json_object_object_add(sub_args, "show_hidden", json_object_new_boolean(show_hidden));
            
            char *sub_result = do_list_dir(sub_args);
            json_object_put(sub_args);
            
            if (sub_result) {
                size_t sub_len = strlen(sub_result);
                if (sub_len > 0) {
                    size_t need_nl = (result_len > 0) ? 1 : 0;
                    if (result_len + need_nl + sub_len + 1 > result_cap) {
                        size_t new_cap = result_cap ? result_cap * 2 : 4096;
                        while (new_cap < result_len + need_nl + sub_len + 1) {
                            new_cap *= 2;
                        }
                        char *new_buf = realloc(result, new_cap);
                        if (!new_buf) {
                            free(sub_result);
                            free(result);
                            closedir(dir);
                            return strdup("[ERR]: Out of memory");
                        }
                        result = new_buf;
                        result_cap = new_cap;
                    }
                    if (need_nl) result[result_len++] = '\n';
                    memcpy(result + result_len, sub_result, sub_len + 1);
                    result_len += sub_len;
                }
                free(sub_result);
            }
        }
    }
    
    closedir(dir);
    
    return result ? result : strdup("");
}

