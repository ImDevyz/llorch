#include <stdio.h>
#include <string.h>
#include <curl/curl.h>
#include "ui.h"
#include "server.h"
#include "config.h"

char *ChatName  = NULL;
char *ToolName  = NULL;
char *ModelName = NULL;

extern cfg config;

int main(void) {
    ChatName  = strdup("None");
    ToolName  = strdup("System");
    ModelName = strdup("Model");

    if (curl_global_init(CURL_GLOBAL_DEFAULT) != CURLE_OK) {
        fprintf(stderr, "curl_global_init failed\n");
        return 1;
    }

    if (!cfgload())
        fprintf(stderr, "Cannot load config, using defaults\n");

    ui_start();

    server_stop();
    cfgfree(&config);
    return 0;
}
