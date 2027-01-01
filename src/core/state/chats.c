#include <stdlib.h>
#include "chats.h"
#include "../server.h"
#include "../config.h"
#include "../utils.h"
#include "ui.h"
#include <stdio.h>
#include <unistd.h>
#include <sys/stat.h>
#include <errno.h>
#include <string.h>

extern char *ChatName;
extern cfg config;

sc mkchat(char* args) {
    if (!args || !*args) {
        sysmsg("[WRN]: Usage: /mkchat <name>\n");
        return ERR;
    }

    char *name = args;
    char *space = strchr(args, ' ');
    if (space) *space = '\0';

    char file_path[4096];
    snprintf(file_path, sizeof(file_path), "%s/%s.jsonl", config.chats_dir, name);

    FILE* file = fopen(file_path, "wx");
    if (file) {
        if (config.default_sysprompt && *config.default_sysprompt) {
            json_object *jstr = json_object_new_string(config.default_sysprompt);
            fprintf(file, "{\"role\":\"system\",\"content\":%s}\n", json_object_to_json_string(jstr));
            json_object_put(jstr);
        }
        fclose(file);
        sysmsg("[MSG]: Successfully created. Use /open to start chatting in it\n");
        return OK;
    } else if (errno == EEXIST) {
        sysmsg("[WRN]: Chat with the same name already exist\n");
        return OK;
    } else {
        syserr("[ERR]: Cannot create %s: %s\n", file_path, strerror(errno));
        return ERR;
    }
}

sc rmchat(char* args) {
    if (!args || !*args) {
        sysmsg("[WRN]: Usage: /rmchat <name>\n");
        return ERR;
    }

    char *name = args;
    char *space = strchr(args, ' ');
    if (space) *space = '\0';

    char file_path[4096];
    snprintf(file_path, sizeof(file_path), "%s/%s.jsonl", config.chats_dir, name);

    if (remove(file_path) == 0) {
        sysmsg("[MSG]: Successfully removed\n");
        return OK;
    } else if (errno == ENOENT && strcmp(name, "NewChat") != 0) {
        syserr("[ERR]: Chat with this name is not exist\n");
        return ERR;
    } else {
        syserr("[ERR]: Cannot remove %s: %s\n", file_path, strerror(errno));
        return ERR;
    }
}

sc renchat(char* args) {
    if (!args || !*args) {
        sysmsg("[WRN]: Usage: /renchat <old name> <new name>\n");
        return ERR;
    }

    char* OldName = args;
    char* NewName = strchr(args, ' ');
    if (!NewName) {
        sysmsg("[WRN]: Usage: /renchat <old name> <new name>\n");
        return ERR;
    }
    *NewName++ = '\0';

    char old_file[4096], new_file[4096];
    snprintf(old_file, sizeof(old_file), "%s/%s.jsonl", config.chats_dir, OldName);
    snprintf(new_file, sizeof(new_file), "%s/%s.jsonl", config.chats_dir, NewName);

    FILE* chat = fopen(old_file, "r");
    if (!chat && errno == ENOENT) {
        syserr("[ERR]: Chat with this name is not exist\n");
        return ERR;
    } else if (!chat) {
        syserr("[ERR]: Cannot rename %s: %s\n", old_file, strerror(errno));
        return ERR;
    }
    fclose(chat);

    if (rename(old_file, new_file) == 0) {
        if (ChatName && !strcmp(ChatName, OldName)) {
            free(ChatName);
            ChatName = strdup(NewName);
        }
        sysmsg("[MSG]: Successfully\n");
        return OK;
    } else {
        syserr("[ERR]: Cannot rename %s: %s\n", old_file, strerror(errno));
        return ERR;
    }
}

sc chopen(char* args) {
    if (!args || !*args) {
        sysmsg("[WRN]: Usage: /open <chat name>\n");
        return ERR;
    }

    char *name = args;
    char *space = strchr(args, ' ');
    if (space) *space = '\0';

    char file_path[4096];
    snprintf(file_path, sizeof(file_path), "%s/%s.jsonl", config.chats_dir, name);

    FILE *chat = fopen(file_path, "r");
    if (strcmp(name, "NewChat") == 0) {
        if (chat) {
            fclose(chat);
            remove(file_path);
        }
        chat = fopen(file_path, "w+");
        if (!chat) {
            syserr("[ERR]: Cannot configure anonymous chat %s: %s\n", file_path, strerror(errno));
            return ERR;
        }
        fclose(chat);
        chat = fopen(file_path, "r");
    } else if (!chat) {
        syserr("[ERR]: Chat with this name is not exist\n");
        return ERR;
    }

    if (messages) json_object_put(messages);
    messages = json_object_new_array();

    char *line = NULL;
    size_t len = 0;

    while (getline(&line, &len, chat) != -1) {
        json_object *item = json_tokener_parse(line);
        if (item) {
            json_object_array_add(messages, item);
        }
    }
    free(line);
    fclose(chat);

    free(ChatName);
    ChatName = strdup(name);
    print_chat();
    return OK;
}

sc chat_save(void) {
    if (!messages || !ChatName || !*ChatName) return ERR;
    char path[4096], tmp[4096];
    snprintf(path, sizeof(path), "%s/%s.jsonl", config.chats_dir, ChatName);
    snprintf(tmp, sizeof(tmp), "%s.tmp", path);
    FILE *f = fopen(tmp, "w");
    if (!f) { syserr("[ERR]: Cannot write %s: %s\n", tmp, strerror(errno)); return ERR; }
    size_t n = json_object_array_length(messages);
    for (size_t i = 0; i < n; i++)
        fprintf(f, "%s\n", json_object_to_json_string_ext(
            json_object_array_get_idx(messages, i), JSON_C_TO_STRING_PLAIN));
    fclose(f);
    if (rename(tmp, path) != 0) { 
        syserr("[ERR]: Rename: %s\n", strerror(errno)); 
        return ERR; 
    }
    return OK;
}

sc sysprompt(char *prompt) {
    if (!prompt || !*prompt) {
        sysmsg("[WRN]: Usage: /sysprompt <text>\n");
        return ERR;
    }
    if (!messages) {
        syserr("[ERR]: There isn't opened chat. Use /open first\n");
        return ERR;
    }

    size_t len = json_object_array_length(messages);
    json_object *first = len ? json_object_array_get_idx(messages, 0) : NULL;
    json_object *jrole = NULL;
    int is_sys = first && json_object_object_get_ex(first, "role", &jrole) && json_object_is_type(jrole, json_type_string) && !strcmp(json_object_get_string(jrole), "system");

    if (is_sys) {
        json_object_object_add(first, "content", json_object_new_string(prompt));
    } else {
        json_object *arr = json_object_new_array();
        json_object *sys = json_object_new_object();
        json_object_object_add(sys, "role", json_object_new_string("system"));
        json_object_object_add(sys, "content", json_object_new_string(prompt));
        json_object_array_add(arr, sys);

        for (size_t i = 0; i < len; i++) json_object_array_add(arr, json_object_get( json_object_array_get_idx(messages, i)));
        json_object_put(messages);
        messages = arr;
    }
    return chat_save();
}
