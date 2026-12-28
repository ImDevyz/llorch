#include "ui.h"
#include "cli.h"
#include "mdflow.h"
#include <sys/ioctl.h>
#include <unistd.h>
#include <string.h>
#include <stdio.h>
#include <json-c/json.h>
#include <stdbool.h>
#include <stdarg.h>

extern char *ChatName;
extern char *ToolName;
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
    sysmsg("Chat with %s on %s", ModelName, ChatName);
    for (int i = 0; i < count; i++) {
        json_object *item = json_object_array_get_idx(messages, i);

        json_object *jrole = NULL, *jcontent = NULL;
        json_object_object_get_ex(item, "role", &jrole);
        json_object_object_get_ex(item, "content", &jcontent);
        
        const char *role = json_object_get_string(jrole);
        const char *content = json_object_get_string(jcontent);
        if (!role || !content) continue;

        print_box();
        if (strcmp(role, "user") == 0) {
            printf(COLOR_USER "\n[%s] You:\n" COLOR_RESET, ChatName);
        } else if (strcmp(role, "assistant") == 0) {
            printf(COLOR_MODEL "\n[%s] %s:\n" COLOR_RESET, ChatName, ModelName);
        } else {
            printf(COLOR_SYSHDR "\n[%s] llorch:\n" COLOR_RESET, ToolName);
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
