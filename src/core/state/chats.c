#include <stdlib.h>
#include "chats.h"
#include "../server.h"
#include "../config.h"
#include "../utils.h"
#include "../agent/sandbox.h"
#include "ui.h"
#include <stdio.h>
#include <unistd.h>
#include <sys/stat.h>
#include <errno.h>
#include <string.h>

extern char *ChatName;
extern cfg config;
extern char workdir[4096];

sc mkchat(char* args) {
    if (!args || !*args) {
        sysmsg("[WRN]: Usage: /mkchat <name> [workdir]\n");
        return ERR;
    }

    char* name = args;
    char* path = strchr(args, ' ');
    char workdir[4096];

    if (path) {
        *path++ = '\0';
        if (resolve(path, workdir, sizeof(workdir)) != 0) {
            syserr("[ERR]: Cannot resolve path: %s\n", path);
            return ERR;
        }
    } else if (!getcwd(workdir, sizeof(workdir))) {
        syserr("[ERR]: Cannot get current directory: %s\n", strerror(errno));
        return ERR;
    }

    char chat_path[4096];
    char conf_path[4096];
    snprintf(chat_path, sizeof(chat_path), "%s/%s.jsonl", config.chats_dir, name);
    snprintf(conf_path, sizeof(conf_path), "%s/%s.json", config.cfgdir, name);

    FILE* chat = fopen(chat_path, "wx");
    if (chat) {
        if (config.default_sysprompt && *config.default_sysprompt) {
            json_object *jstr = json_object_new_string(config.default_sysprompt);
            fprintf(chat, "{\"role\":\"system\",\"content\":%s}\n", json_object_to_json_string(jstr));
            json_object_put(jstr);
        }
        fclose(chat);
        sysmsg("[MSG]: Chat created\n");
    } else if (errno == EEXIST) {
        sysmsg("[WRN]: Chat with the same name already exist\n");
    } else {
        syserr("[ERR]: Cannot create %s: %s\n", chat_path, strerror(errno));
        return ERR;
    }

    FILE* conf = fopen(conf_path, "wx");
    if (conf) {
        struct json_object *root = json_object_new_object();
        
        json_object_object_add(root, "workdir", json_object_new_string(workdir));
        
        struct json_object *rules_arr = json_object_new_array();
        for (int i = 0; i < config.sandbox_rules_count; i++) {
            struct json_object *rule = json_object_new_object();
            
            json_object_object_add(rule, "path", json_object_new_string(config.sandbox_rules[i].path));
            
            const char *perms_str = "";
            if (config.sandbox_rules[i].perms == (PERM_VIEW | PERM_INTERACT)) {
                perms_str = "all";
            } else if (config.sandbox_rules[i].perms & PERM_VIEW) {
                perms_str = "view";
            } else if (config.sandbox_rules[i].perms & PERM_INTERACT) {
                perms_str = "interact";
            }
            json_object_object_add(rule, "perms", json_object_new_string(perms_str));
            
            json_object_object_add(rule, "allow", json_object_new_boolean(config.sandbox_rules[i].allow));
            
            json_object_array_add(rules_arr, rule);
        }
        json_object_object_add(root, "rules", rules_arr);
        
        fprintf(conf, "%s\n", json_object_to_json_string_ext(root, JSON_C_TO_STRING_PRETTY));
        json_object_put(root);
        fclose(conf);
        sysmsg("[MSG]: Config is set up\n");
    } else if (errno == EEXIST) {
        sysmsg("[WRN]: Chat with the same name already exist\n");
    } else {
        syserr("[ERR]: Cannot create %s: %s\n", conf_path, strerror(errno));
        return ERR;
    }
    
    sysmsg("[MSG]: Successfully. Use /open to start chatting in it\n");
    return OK;
}

sc rmchat(char* args) {
    if (!args || !*args) {
        sysmsg("[WRN]: Usage: /rmchat <name>\n");
        return ERR;
    }

    char *name = args;
    char *space = strchr(args, ' ');
    if (space) *space = '\0';

    char chat_path[4096];
    snprintf(chat_path, sizeof(chat_path), "%s/%s.jsonl", config.chats_dir, name);

    if (remove(chat_path) == 0) {
        sysmsg("[MSG]: Chat removed\n");
    } else if (errno == ENOENT && strcmp(name, "NewChat") != 0) {
        syserr("[ERR]: Chat with this name is not exist\n");
        return ERR;
    } else {
        syserr("[ERR]: Cannot remove %s: %s\n", chat_path, strerror(errno));
        return ERR;
    }

    char conf_path[4096];
    snprintf(conf_path, sizeof(conf_path), "%s/%s.json", config.cfgdir, name);

    if (remove(conf_path) == 0) {
        sysmsg("[MSG]: Chat config removed\n");
    } else if (errno == ENOENT && strcmp(name, "NewChat") != 0) {
        syserr("[ERR]: Config with this name is not exist\n");
        return ERR;
    } else {
        syserr("[ERR]: Cannot remove %s: %s\n", conf_path, strerror(errno));
        return ERR;
    }
    sysmsg("[MSG]: Successfully");
    return OK;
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
    if (access(new_file, F_OK) == 0) {
        syserr("[ERR]: Chat with this name already exist\n");
        return ERR;
    }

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
        sysmsg("[MSG]: Chat successfully renamed\n");
    } else {
        syserr("[ERR]: Cannot rename %s: %s\n", old_file, strerror(errno));
        return ERR;
    }

    snprintf(old_file, sizeof(old_file), "%s/%s.json", config.cfgdir, OldName);
    snprintf(new_file, sizeof(new_file), "%s/%s.json", config.cfgdir, NewName);
    if (access(new_file, F_OK) == 0) {
        snprintf(old_file, sizeof(old_file), "%s/%s.jsonl", config.chats_dir, OldName);
        snprintf(new_file, sizeof(new_file), "%s/%s.jsonl", config.chats_dir, NewName);
        syserr("[ERR]: Chat config file with this name already exist\n");
        if (rename(new_file, old_file) == 0) {
            if (ChatName && !strcmp(ChatName, NewName)) {
                free(ChatName);
                ChatName = strdup(OldName);
            }
        } else {
            syserr("[ERR]: Failed to rename chat back. Please, do it manually\n");
        }
        return ERR;
    }

    FILE* conf = fopen(old_file, "r");
    if (!conf && errno == ENOENT) {
        syserr("[ERR]: Chat with this name is not exist\n");
        return ERR;
    } else if (!conf) {
        syserr("[ERR]: Cannot rename %s: %s\n", old_file, strerror(errno));
        return ERR;
    }
    fclose(conf);

    if (rename(old_file, new_file) == 0) {
        sysmsg("[MSG]: Chat config successfully renamed\n");
    } else {
        syserr("[ERR]: Cannot rename %s: %s\n", old_file, strerror(errno));
        return ERR;
    }
    return OK;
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
        mkchat(name);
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
    load_rules();
    if (workdir) chdir(workdir);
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
