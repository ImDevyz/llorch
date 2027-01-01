#include <stdlib.h>
#include "utils.h"
#include "server.h"
#include "config.h"
#include "state/chats.h"
#include "ui.h"
#include <stdio.h>
#include <unistd.h>
#include <sys/stat.h>
#include <errno.h>
#include <string.h>

extern cfg config;
extern int think_mode;

sc resolve(const char *path, char *out, int out_size) {
    if (!path || !*path || !out || out_size <= 0) return ERR;
    
    char tmp[4096];
    if (path[0] == '~') {
        const char *home = getenv("HOME");
        if (!home) return ERR;
        snprintf(tmp, sizeof(tmp), "%s%s", home, path + 1);
        path = tmp;
    }
    
    if (realpath(path, out)) return OK;
    
    char pcopy[4096];
    snprintf(pcopy, sizeof(pcopy), "%s", path);
    
    char *base = strrchr(pcopy, '/');
    if (!base) {
        if (!getcwd(out, out_size)) return ERR;
        size_t len = strlen(out);
        snprintf(out + len, out_size - len, "/%s", path);
        return OK;
    }
    
    *base = '\0';
    const char *dir = pcopy;
    if (*dir == '\0') dir = "/";
    
    char resolved_dir[4096];
    if (!realpath(dir, resolved_dir)) {
        snprintf(out, out_size, "%s", path);
        return OK; 
    }
    
    snprintf(out, out_size, "%s/%s", resolved_dir, base + 1);
    return OK;
}

sc pexit(char* args) {
    (void)args;
    server_stop();
    char path[4096];
    snprintf(path, sizeof(path), "%s/NewChat.jsonl", config.chats_dir);
    FILE* f = fopen(path, "r");
    if (f) rmchat("NewChat");
    return QUIT;
}

sc think(char* args) {
    if (!args || !*args) {
        sysmsg("[WRN]: Usage: /think <off|low|medium|high|xhigh>\n");
        return ERR;
    }

    char *mode = args;
    char *space = strchr(args, ' ');
    if (space) *space = '\0';

    if (!strcmp(mode, "off")) think_mode = 0;
    else if (!strcmp(mode, "low")) think_mode = 1;
    else if (!strcmp(mode, "medium")) think_mode = 2;
    else if (!strcmp(mode, "high")) think_mode = 3;
    else if (!strcmp(mode, "xhigh")) think_mode = 4;
    else { 
        syserr("[ERR]: Unknown level: %s\n", mode);
        return ERR;
    }
    sysmsg("[MSG]: Successfully\n");
    return OK;
}

void mkdir_p(const char *path) {
    if (!path || !*path) return;
    char buf[4096];
    snprintf(buf, sizeof(buf), "%s", path);
    for (char *p = buf + 1; *p; p++) {
        if (*p == '/') {
            *p = '\0';
            mkdir(buf, 0755);
            *p = '/';
        }
    }
    mkdir(buf, 0755);
}
