#include "sandbox.h"
#include "../utils.h"
#include "../config.h"
#include "ui.h"
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <unistd.h>

extern cfg config;
extern char* ChatName;

static sb_rule_t *rules = NULL;
static int nrules = 0, rcap = 0;
char workdir[4096];

static void add_rule(const char *path, tool_perm perms, bool allow) {
    if (nrules >= rcap) {
        rcap = rcap ? rcap * 2 : 8;
        rules = realloc(rules, rcap * sizeof(sb_rule_t));
    }
    rules[nrules].path  = strdup(path);
    rules[nrules].perms = perms;
    rules[nrules].allow = allow;
    nrules++;
}

bool sb_check(const char *path, tool_perm need) {
    if (!path || !*path) return false;

    size_t plen = strlen(path);
    int best = -1;
    size_t bestlen = 0;
    
    for (int i = 0; i < nrules; i++) {
        size_t rl = strlen(rules[i].path);
        if (rl > plen) continue;
        if (strncmp(path, rules[i].path, rl) != 0) continue;
        
        if (rl < plen && path[rl] != '/') continue;
        
        if (rl >= bestlen) {
            bestlen = rl;
            best = i;
        }
    }
    
    if (best < 0)           return false;
    if (!rules[best].allow) return false;
    return (rules[best].perms & need) == need;
}

sc sandbox(char *args) {
    if (!args || !*args) {
        syserr("Usage: /sandbox <allow|block> <view|interact|all> <path>\n");
        return ERR;
    }

    char *action = args;
    char *space = strchr(args, ' ');
    if (!space) {
        syserr("Usage: /sandbox <allow|block> <view|interact|all> <path>\n");
        return ERR;
    }
    *space++ = '\0';

    char *type = space;
    space = strchr(space, ' ');
    if (!space) {
        syserr("Usage: /sandbox <allow|block> <view|interact|all> <path>\n");
        return ERR;
    }
    *space++ = '\0';

    char *path = space;

    bool allow;
    if (!strcmp(action, "allow")) {
        allow = true;
    } else if (!strcmp(action, "block")) {
        allow = false;
    } else {
        syserr("[WRN]: Invalid action: %s. Use 'allow' or 'block'\n", action);
        return ERR;
    }

    tool_perm perms;
    if (!strcmp(type, "view")) {
        perms = PERM_VIEW;
    } else if (!strcmp(type, "interact")) {
        perms = PERM_INTERACT;
    } else if (!strcmp(type, "all")) {
        perms = PERM_VIEW | PERM_INTERACT;
    } else {
        syserr("Invalid type: %s. Use 'view', 'interact' or 'all'\n", type);
        return ERR;
    }

    char rpath[4096];
    if (resolve(path, rpath, sizeof(rpath)) != 0) {
        syserr("[ERR]: Cannot resolve path: %s\n", path);
        return ERR;
    }

    add_rule(rpath, perms, allow);
    save_rules();
    sysmsg("[MSG]: Sandbox rule added: %s %s %s\n", action, type, rpath);
    return OK;
}

void load_rules() {
    for (int i = 0; i < nrules; i++) {
        free(rules[i].path);
    }
    free(rules);
    rules = NULL;
    nrules = 0;
    rcap = 0;

    char conf_path[4096];
    snprintf(conf_path, sizeof(conf_path), "%s/%s.json", config.cfgdir, ChatName);
    
    struct json_object *root = json_object_from_file(conf_path);
    if (!root) {
        for (int i = 0; i < config.sandbox_rules_count; i++) {
            add_rule(config.sandbox_rules[i].path, config.sandbox_rules[i].perms, config.sandbox_rules[i].allow);
        }
        return;
    }

    struct json_object *jworkdir;
    if (json_object_object_get_ex(root, "workdir", &jworkdir) && json_object_is_type(jworkdir, json_type_string)) {
        snprintf(workdir, sizeof(workdir), "%s", json_object_get_string(jworkdir));
        
        add_rule(workdir, PERM_VIEW | PERM_INTERACT, true);
    }

    struct json_object *jrules;
    if (json_object_object_get_ex(root, "rules", &jrules) && json_object_is_type(jrules, json_type_array)) {
        int n = json_object_array_length(jrules);
        for (int i = 0; i < n; i++) {
            struct json_object *rule = json_object_array_get_idx(jrules, i);
            struct json_object *jpath, *jperms, *jallow;
            if (!json_object_object_get_ex(rule, "path", &jpath) ||
                !json_object_object_get_ex(rule, "perms", &jperms) ||
                !json_object_object_get_ex(rule, "allow", &jallow)) continue;

            char resolved[4096];
            if (resolve(json_object_get_string(jpath), resolved, sizeof(resolved)) != 0) {
                continue;
            }

            const char *perms_str = json_object_get_string(jperms);
            int perms = 0;
            if (!strcmp(perms_str, "all")) {
                perms = PERM_VIEW | PERM_INTERACT;
            } else {
                if (strstr(perms_str, "view"))     perms |= PERM_VIEW;
                if (strstr(perms_str, "interact")) perms |= PERM_INTERACT;
            }

            add_rule(resolved, perms, json_object_get_boolean(jallow));
        }
    }

    json_object_put(root);
}

void save_rules() {
    if (!ChatName || !*ChatName) return;

    char conf_path[4096];
    snprintf(conf_path, sizeof(conf_path), "%s/%s.json", config.cfgdir, ChatName);

    struct json_object *root = json_object_new_object();
    
    json_object_object_add(root, "workdir", json_object_new_string(workdir));
    
    struct json_object *rules_arr = json_object_new_array();
    for (int i = 0; i < nrules; i++) {
        struct json_object *rule = json_object_new_object();
        
        json_object_object_add(rule, "path", json_object_new_string(rules[i].path));
        
        const char *perms_str = "";
        if (rules[i].perms == (PERM_VIEW | PERM_INTERACT)) {
            perms_str = "all";
        } else if (rules[i].perms & PERM_VIEW) {
            perms_str = "view";
        } else if (rules[i].perms & PERM_INTERACT) {
            perms_str = "interact";
        }
        json_object_object_add(rule, "perms", json_object_new_string(perms_str));
        
        json_object_object_add(rule, "allow", json_object_new_boolean(rules[i].allow));
        
        json_object_array_add(rules_arr, rule);
    }
    json_object_object_add(root, "rules", rules_arr);

    json_object_to_file_ext(conf_path, root, JSON_C_TO_STRING_PRETTY);
    json_object_put(root);
}
