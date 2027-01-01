#include "sandbox.h"
#include "../utils.h"
#include "ui.h"
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <unistd.h>

static sb_rule_t *rules = NULL;
static int nrules = 0, rcap = 0;
static char workdir[4096];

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

void sb_init(const char *wd) {
    // Сохраняем workdir
    snprintf(workdir, sizeof(workdir), "%s", wd);
    
    // Дефолт: ~/.cache/llorch → полный доступ
    char cache[4096];
    if (resolve("~/.cache/llorch", cache, sizeof(cache)) == 0) {
        add_rule(cache, PERM_VIEW | PERM_INTERACT, true);
    }
    
    // Дефолт: workdir → только view
    add_rule(workdir, PERM_VIEW, true);
    
    // Дефолт deny: чувствительные файлы
    char ssh[4096], gitconfig[4096];
    if (resolve("~/.ssh", ssh, sizeof(ssh)) == 0)
        add_rule(ssh, PERM_VIEW | PERM_INTERACT, false);
     if (resolve("~/.gitconfig", gitconfig, sizeof(gitconfig)) == 0)
        add_rule(gitconfig, PERM_VIEW | PERM_INTERACT, false);
}

bool sb_check(const char *path, tool_perm need) {
    if (!path || !*path) return false; // На всякий случай

    size_t plen = strlen(path);
    int best = -1;
    size_t bestlen = 0;
    
    for (int i = 0; i < nrules; i++) {
        size_t rl = strlen(rules[i].path);
        if (rl > plen) continue;
        if (strncmp(path, rules[i].path, rl) != 0) continue;
        
        // Граница пути: если путь длиннее правила, следующий символ должен быть '/'
        if (rl < plen && path[rl] != '/') continue;
        
        // LPM: самое глубокое совпадение, при равной длине — последнее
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

    // Парсим action (allow/block)
    char *action = args;
    char *space = strchr(args, ' ');
    if (!space) {
        syserr("Usage: /sandbox <allow|block> <view|interact|all> <path>\n");
        return ERR;
    }
    *space++ = '\0';

    // Парсим perm type (view/interact/all)
    char *type = space;
    space = strchr(space, ' ');
    if (!space) {
        syserr("Usage: /sandbox <allow|block> <view|interact|all> <path>\n");
        return ERR;
    }
    *space++ = '\0';

    // Путь — остаток строки
    char *path = space;

    // Определяем allow/deny
    bool allow;
    if (!strcmp(action, "allow")) {
        allow = true;
    } else if (!strcmp(action, "block")) {
        allow = false;
    } else {
        syserr("[WRN]: Invalid action: %s. Use 'allow' or 'block'\n", action);
        return ERR;
    }

    // Определяем perms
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

    // Разворачиваем ~
    char rpath[4096];
    if (resolve(path, rpath, sizeof(rpath)) != 0) {
        syserr("[ERR]: Cannot resolve path: %s\n", path);
        return ERR;
    }

    // Добавляем правило
    add_rule(rpath, perms, allow);
    sysmsg("[MSG]: Sandbox rule added: %s %s %s\n", action, type, rpath);
    return OK;
}
