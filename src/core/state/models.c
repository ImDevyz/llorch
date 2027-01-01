#include <stdlib.h>
#include "models.h"
#include "../config.h"
#include "ui.h"
#include <stdio.h>
#include <unistd.h>
#include <sys/stat.h>
#include <errno.h>
#include <string.h>

extern cfg config;

sc addmodel(char* args) {
    if (!args || !*args) {
        sysmsg("[WRN]: Usage: /addmodel <name> <path to .gguf>\n");
        return ERR;
    }

    char* name = args;
    char* path = strchr(args, ' ');
    if (!path) {
        sysmsg("[WRN]: Usage: /addmodel <name> <path to .gguf>\n");
        return ERR;
    }
    *path++ = '\0';

    char link_path[4096];
    snprintf(link_path, sizeof(link_path), "%s/%s.gguf", config.models_dir, name);
    char gguf_path[4096];
    if (resolve(path, gguf_path, sizeof(gguf_path)) != 0) {
        syserr("[ERR]: Cannot resolve GGUF path: %s", strerror(errno));
        return ERR;
    }

    char abs[4096];
    if (!realpath(gguf_path, abs)) {
        syserr("[ERR]: Cannot resolve %s: %s\n", gguf_path, strerror(errno));
        return ERR;
    }
    if (symlink(abs, link_path) != 0) {
        syserr("[ERR]: Cannot save %s: %s\n", name, strerror(errno));
        return ERR;
    }
    sysmsg("[MSG]: Successfully\n");
    return OK;
}
