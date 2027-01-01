#include "ui.h"
#include "cli.h"
#include "mdflow/mdflow.h"
#include <sys/ioctl.h>
#include <unistd.h>
#include <string.h>
#include <stdio.h>
#include <json-c/json.h>
#include <stdbool.h>
#include <stdarg.h>

extern char *ChatName;
extern char *ModelName;
extern struct json_object *messages;
static mdflow_t *mf = NULL;

mdflow_config_t mdfcfg = {
    .theme = MDFLOW_THEME_DEFAULT,
    .plain = 0,
    .osc8  = 1
};

static void out_cb(const char *str, int size, void *userdata) {
    (void)userdata;
    write(STDOUT_FILENO, str, (size_t)size);
}

void print(const char *text, bool is_think) {
    if (is_think) { 
        printf(COLOR_THINK "%s" COLOR_RESET, text);
        fflush(stdout);
        return;
    }

    if (!mf) {
        syserr("Failed to render Markdown\n");
        return;
    }
    mdflow_write(mf, text, (int)strlen(text));
    fflush(stdout);
}

void print_flush(void) {
    if (mf) {
        mdflow_close(mf);
        mf = NULL;
    }
    printf(COLOR_RESET);
    fflush(stdout);
}

void print_chat() {
    int count = json_object_array_length(messages);
    printf("\033[2J\033[H");
    sysmsg("Chat with %s on %s\n", ModelName, ChatName);
    bool in_assistant_turn = true;
    for (int i = 0; i < count; i++) {
        json_object *item = json_object_array_get_idx(messages, i);

        json_object *jrole = NULL, *jcontent = NULL;
        json_object_object_get_ex(item, "role", &jrole);
        json_object_object_get_ex(item, "content", &jcontent);
        
        const char *role = json_object_get_string(jrole);
        const char *content = json_object_get_string(jcontent);
        if (!role || !content) continue;

        if (strcmp(role, "system") == 0) {
            continue;
        } else if (strcmp(role, "user") == 0) {
            in_assistant_turn = false;
            print_box();
            printf(COLOR_USER "\n[%s] You:\n" COLOR_RESET, ChatName);
        } else if (strcmp(role, "assistant") == 0) {
            if (!in_assistant_turn) {
                print_box();
                printf(COLOR_MODEL "\n[%s] %s:\n" COLOR_RESET, ChatName, ModelName);
                in_assistant_turn = true;
            }
            json_object *jrsng = NULL;
            if (json_object_object_get_ex(item, "reasoning_content", &jrsng) &&
                json_object_is_type(jrsng, json_type_string)) {
                const char *rsng = json_object_get_string(jrsng);
                if (rsng && *rsng) {
                    printf(COLOR_THINK "%s\n\n" COLOR_RESET, rsng);
                }
            }
        } else if (strcmp(role, "tool") == 0) {
            json_object *jmeta = NULL;
            json_object_object_get_ex(item, "meta", &jmeta);
    
            const char *tool_name = "?";
            const char *tool_args = "{}";
    
            if (jmeta) {
                json_object *jtool = NULL, *jargs = NULL;
                json_object_object_get_ex(jmeta, "tool", &jtool);
                json_object_object_get_ex(jmeta, "args", &jargs);
                tool_name = jtool ? json_object_get_string(jtool) : "?";
                tool_args = jargs ? json_object_to_json_string_ext(jargs, JSON_C_TO_STRING_NOSLASHESCAPE) : "{}";
            }
            printf(COLOR_SYSMSG "[%s] %s" COLOR_RESET, tool_name, tool_args);
    
            int lines = 0;
            for (const char *p = content; *p; p++) if (*p == '\n') lines++;
            printf(COLOR_THINK " → %d lines\n" COLOR_RESET, lines + 1);
            continue;
        }
        print_flush();
        mf = mdflow_open(0, &mdfcfg, out_cb, NULL);
        mdflow_write(mf, content, (int)strlen(content));
        print_flush();
    }
}

void print_begin(void) {
    if (!mf) {
        mf = mdflow_open(0, &mdfcfg, out_cb, NULL);
    }
}

void modelans(void) {
    print_box();
    print_begin();
    printf(COLOR_MODEL "[%s] %s:\n" COLOR_RESET, ChatName, ModelName);
}


void sysmsg(const char* text, ...) {
    va_list ap; va_start(ap, text);
    printf(COLOR_SYSMSG); vprintf(text, ap); printf(COLOR_RESET);
    fflush(stdout); va_end(ap);
}

void syserr(const char* text, ...) {
    va_list ap; va_start(ap, text);
    printf(COLOR_ERROR); vprintf(text, ap); printf(COLOR_RESET);
    fflush(stdout); va_end(ap);
}
