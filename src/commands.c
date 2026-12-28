#include <stdlib.h>
#include "commands.h"
#include "server.h"
#include "config.h"
#include "ui.h"
#include <stdio.h>
#include <unistd.h>
#include <sys/stat.h>
#include <errno.h>
#include <string.h>

extern char *ChatName;
extern char *ToolName;
extern char *ModelName;
extern cfg config;
extern int think_mode;

sc mkchat(char* name, char* arg2) {
    (void)arg2;
    if (!name || !*name) {
        syserr("Invalid arguments. Type /help if you have troubles\n");
        return ERR;
    }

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
        sysmsg("Successfully created\nUse /open to start chatting in it\n");
        return OK;
    } else if (errno == EEXIST) {
        sysmsg("Chat with the same name already exist\n");
        return OK;
    } else {
        syserr("Cannot create %s: %s\n", file_path, strerror(errno));
        return ERR;
    }
}

sc rmchat(char *name, char* arg2) {
    (void)arg2;
    if (!name || !*name) {
        syserr("Invalid arguments. Type /help if you have troubles\n");
        return ERR;
    }

    char file_path[4096];
    snprintf(file_path, sizeof(file_path), "%s/%s.jsonl", config.chats_dir, name);

    if (remove(file_path) == 0) {
        sysmsg("Successfully removed\n");
        return OK;
    } else if (errno == ENOENT && strcmp(name, "NewChat") != 0) {
        syserr("Chat with this name is not exist\n");
        return ERR;
    } else {
        syserr("Cannot remove %s: %s\n", file_path, strerror(errno));
        return ERR;
    }
}

sc chopen(char *name, char *arg2) {
    (void)arg2;
    if (!name || !*name) {
        syserr("Invalid arguments. Type /help if you have troubles\n");
        return ERR;
    }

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
            syserr("Cannot configure anonymous chat %s: %s\n", file_path, strerror(errno));
            return ERR;
        }
        fclose(chat);
        chat = fopen(file_path, "r");
    } else if (!chat) {
        syserr("Chat with this name is not exist\n");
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

sc resolve(const char *path, char *out, int out_size) {
    if (!path || !*path || !out || out_size <= 0) return ERR;
    int allocated = 0;
    if (path[0] == '~') {
        const char *home = getenv("HOME");
        if (!home) {
            syserr("$HOME not set\n");
            return ERR;
        }
        allocated = snprintf(out, out_size, "%s%s", home, path + 1);
    } else {
        allocated = snprintf(out, out_size, "%s", path);
    }
    return allocated >= out_size ? ERR : OK;
}

sc renchat(char* OldName, char* NewName) {
    if ((!OldName || !*OldName) || (!NewName || !*NewName)) {
        syserr("Invalid arguments. Type /help if you have troubles\n");
        return ERR;
    }

    char old_file[4096], new_file[4096];
    snprintf(old_file, sizeof(old_file), "%s/%s.jsonl", config.chats_dir, OldName);
    snprintf(new_file, sizeof(new_file), "%s/%s.jsonl", config.chats_dir, NewName);

    FILE* chat = fopen(old_file, "r");
    if (!chat && errno == ENOENT) {
        syserr("Chat with this name is not exist\n");
        return ERR;
    } else if (!chat) {
        syserr("Cannot rename %s: %s\n", old_file, strerror(errno));
        return ERR;
    }
    fclose(chat);

    if (rename(old_file, new_file) == 0) {
        if (ChatName && !strcmp(ChatName, OldName)) {
            free(ChatName);
            ChatName = strdup(NewName);
        }
        sysmsg("Successfully renamed\n");
        return OK;
    } else {
        syserr("Cannot rename %s: %s\n", old_file, strerror(errno));
        return ERR;
    }
}

sc addmodel(char* path, char* name) {
    if ((!name || !*name) || (!path || !*path)) {
        syserr("Invalid arguments. Type /help if you have troubles\n");
        return ERR;
    }

    char link_path[4096];
    snprintf(link_path, sizeof(link_path), "%s/%s.gguf", config.models_dir, name);
    char gguf_path[4096];
    if (resolve(path, gguf_path, sizeof(gguf_path)) != 0) {
        syserr("Cannot resolve GGUF path: %s", strerror(errno));
        return ERR;
    }

    char abs[4096];
    if (!realpath(gguf_path, abs)) {
        syserr("Cannot resolve %s: %s\n", gguf_path, strerror(errno));
        return ERR;
    }
    if (symlink(abs, link_path) != 0) {
        syserr("Cannot save %s: %s\n", name, strerror(errno));
        return ERR;
    }
    sysmsg("Saved\n");
    return OK;
}

sc pexit(char* nil1, char* nil2) {
    (void)nil1; (void)nil2;
    server_stop();
    rmchat("NewChat", NULL);
    return QUIT;
}

sc chat_save(void) {
    if (!messages || !ChatName || !*ChatName) return ERR;
    char path[4096], tmp[4096];
    snprintf(path, sizeof(path), "%s/%s.jsonl", config.chats_dir, ChatName);
    snprintf(tmp, sizeof(tmp), "%s.tmp", path);
    FILE *f = fopen(tmp, "w");
    if (!f) { syserr("Cannot write %s: %s\n", tmp, strerror(errno)); return ERR; }
    size_t n = json_object_array_length(messages);
    for (size_t i = 0; i < n; i++)
        fprintf(f, "%s\n", json_object_to_json_string_ext(
            json_object_array_get_idx(messages, i), JSON_C_TO_STRING_PLAIN));
    fclose(f);
    if (rename(tmp, path) != 0) { 
        syserr("rename: %s\n", strerror(errno)); 
        return ERR; 
    }
    sysmsg("Successfully!\n");
    return OK;
}

sc sysprompt(char *prompt, char *nil) {
    (void)nil;
    if (!prompt || !*prompt) { syserr("Usage: /sysprompt <text>\n"); return ERR; }
    if (!messages) { syserr("Chat is not open. Use /open first\n"); return ERR; }

    size_t len = json_object_array_length(messages);
    json_object *first = len ? json_object_array_get_idx(messages, 0) : NULL;
    json_object *jrole = NULL;
    int is_sys = first && json_object_object_get_ex(first, "role", &jrole) &&
                 json_object_is_type(jrole, json_type_string) &&
                 !strcmp(json_object_get_string(jrole), "system");

    if (is_sys) {
        json_object_object_add(first, "content", json_object_new_string(prompt));
    } else {
        json_object *arr = json_object_new_array();
        json_object *sys = json_object_new_object();
        json_object_object_add(sys, "role", json_object_new_string("system"));
        json_object_object_add(sys, "content", json_object_new_string(prompt));
        json_object_array_add(arr, sys);

        for (size_t i = 0; i < len; i++)
            json_object_array_add(arr, json_object_get(
                json_object_array_get_idx(messages, i)));
        json_object_put(messages);
        messages = arr;
    }
    return chat_save();
}

sc think(char *arg, char *nil) {
    (void)nil;
    if (!arg || !*arg) {
        static const char *n[] = {"off","xhigh","medium","low"};
        sysmsg("Thinking: %s\nUsage: /think off|xhigh|medium|low\n", n[think_mode]);
        return OK;
    }
    if (!strcmp(arg, "off"))         think_mode = 0;
    else if (!strcmp(arg, "xhigh"))  think_mode = 1;
    else if (!strcmp(arg, "medium")) think_mode = 2;
    else if (!strcmp(arg, "low"))    think_mode = 3;
    else { syserr("Unknown level: %s\n", arg); return ERR; }
    sysmsg("Thinking set\n");
    return OK;
}

void mkdir_p(const char *path) {
    if (!path || !*path) return;
    char buf[4096];
    snprintf(buf, sizeof buf, "%s", path);
    for (char *p = buf + 1; *p; p++) {
        if (*p == '/') {
            *p = '\0';
            mkdir(buf, 0755);
            *p = '/';
        }
    }
    mkdir(buf, 0755);
}
