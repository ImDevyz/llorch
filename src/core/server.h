#pragma once
#include <json-c/json.h>
#include <sys/types.h>
#include "utils.h"

extern pid_t server_pid;
extern struct json_object* messages;

sc load_model(char* args);
void server_stop();
sc hchat(char* text);
void chat_append(const char* role, const char* content);
void chat_append_msg(struct json_object* msg);

struct json_object *cut_context(void);
