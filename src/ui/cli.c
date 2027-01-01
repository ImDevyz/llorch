#include "ui.h"
#include "cli.h"
#include "completion.h"
#include <sys/ioctl.h>
#include <unistd.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <readline/readline.h>
#include <readline/history.h>
#include "../core/server.h"
#include "../core/config.h"
#include "../core/state/chats.h"
#include "../core/state/models.h"
#include "../core/utils.h"
#include "../core/agent/sandbox.h"

extern char *ModelName;
extern char *ChatName;
extern cfg config;

sc help(char *args) {
    (void)args;
    printf("To write a command use '/[command] [args]'\n");
    for (int i = 0; cmds[i].name; i++)
        printf("- /%s %s\n", cmds[i].name, cmds[i].help);
    return OK;
}

const struct cmd cmds[] = {
    {"help",      help,       "List of commands",                    NULL, NULL},
    {"load",      load_model, "<path> Start server",                 config.models_dir, ".gguf"},
    {"mkchat",    mkchat,     "<name> Create chat",                  NULL, NULL},
    {"rmchat",    rmchat,     "<name> Delete chat",                  config.chats_dir, ".jsonl"},
    {"open",      chopen,     "<name> Open chat",                    config.chats_dir, ".jsonl"},
    {"renchat",   renchat,    "<old> <new> Rename chat",             config.chats_dir, ".jsonl"},
    {"addmodel",  addmodel,   "<path> <name> Add model",             NULL, NULL},
    {"exit",      pexit,      "Quit",                                NULL, NULL},
    {"sysprompt", sysprompt,  "<text> Set system prompt",            NULL, NULL},
    {"think",     think,      "<off|low|medium|xhigh>",              NULL, NULL},
    {"sandbox",   sandbox,    "<allow|block> <view|interact> <path>",NULL, NULL},
    {NULL, NULL, NULL, NULL, NULL}
};

void print_box() {
    printf("\n");
    struct winsize w;
    if (ioctl(STDOUT_FILENO, TIOCGWINSZ, &w) == 0) {
        for (int i = 0; i < w.ws_col; i++) printf(COLOR_THINK "\xe2\x94\x80" COLOR_RESET);
    }
}

sc hcomm(char *buf) {
    char *cmd = buf + 1;
    char *args = strchr(cmd, ' ');
    if (args) {
        *args++ = '\0';
    } else {
        args = NULL;
    }

    for (int i = 0; cmds[i].name; i++) {
        if (!strcmp(cmd, cmds[i].name))
            return cmds[i].handler(args);
    }

    syserr("Undefined command\n");
    return ERR;
}

void ui_start() {
    printf("\033[2J\033[H");
    completion_set();
    using_history();

    printf("\033[1;38;5;183m"
        "                                               ╭─────────────────────────────────────────────────────╮\n"
        "   █     █      ███  ████   ███  █   █         │llorch v0.1                                          │\n"
        "   █░    █░    █ ░░█ █░░░█ █ ░░░ █░  █░        │Type /load <path/name> to load server with this model│\n"
        "   █░░   █░░   █░ ░█░████░░█░ ░░░█████░░       │To manage chats use:                                 │\n"
        "   █░░   █░░   █░░ █░█░░█░ █░░   █░░░█░░       ├─ /mkchat <name>   to make chat                      │\n"
        "   █████ █████  ███ ░█░░░█░ ███  █░░░█░░       ├─ /rmchat <name>   to remove chat                    │\n"
        "    ░░░░░ ░░░░░  ░░░ ░░░  ░  ░░░  ░░  ░░       ├─ /open <name>     to open chat                      │\n"
        "     ░░░░░ ░░░░░  ░░░  ░   ░  ░░░  ░   ░       │To get more info type /help                          │\n"
        "                                               ╰─────────────────────────────────────────────────────╯"
        COLOR_RESET "\n");

    while (1) {
        printf("\n");
        print_box();
        char prompt[256];
        snprintf(prompt, sizeof(prompt), "\n\001%s\002[%s] You:\n\001%s\002> ", COLOR_USER, ChatName, COLOR_RESET);

        printf("\x1b[>1u");
        fflush(stdout);
        char *line = readline(prompt);
        printf("\x1b[<1u");
        fflush(stdout);
        if (!line) {
            printf("\nBye!\n\n");
            break;
        }
        if (*line) add_history(line);

        if (line[0] == '/') {
            sc code = hcomm(line);
            if (code == QUIT) {
                cfgfree(&config);
                free(line);
                break;
            }
        } else if (line[0]) {
            hchat(line);
        }

        free(line);
    }
}
