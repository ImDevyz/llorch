#include "server.h"
#include "utils.h"
#include "config.h"
#include "agent/tools.h"
#include "state/chats.h"
#include "ui.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <signal.h>
#include <sys/wait.h>
#include <termios.h>
#include <time.h>
#include <curl/curl.h>
#include <stdbool.h>
#include <errno.h>

pid_t server_pid = -1;
int think_mode = 1;
struct json_object *messages = NULL;

static volatile sig_atomic_t gen_abort = 0;

extern char *ModelName;
extern char *ChatName;
extern cfg config;

static void on_sigint(int s) {
    (void)s;
    gen_abort = 1;
}

static int cb_progress(void *u, curl_off_t a, curl_off_t b, curl_off_t c, curl_off_t d) {
    (void)u;(void)a;(void)b;(void)c;(void)d;
    return gen_abort ? 1 : 0;
}

struct ToolCallAcc {
    char *id;
    char *name;
    char *args;
    size_t arglen, argcap;
};

struct Stream {
    char *line;
    size_t llen;
    size_t lcap;
    char *ans;
    size_t alen;
    size_t acap;
    char *rsng;
    size_t rlen;
    size_t rcap;
    int thinking;
    struct ToolCallAcc *calls;
    int ncalls;
    int calls_cap;
};

static struct ToolCallAcc *ensure_call(struct Stream *s, int index) {
    if (index >= s->calls_cap) {
        int ccap = s->calls_cap ? s->calls_cap * 2 : 4;
        while (ccap <= index) ccap *= 2;
        struct ToolCallAcc *c = realloc(s->calls, (size_t)ccap * sizeof(*c));
        if (!c) return NULL;
        memset(c + s->calls_cap, 0, (size_t)(ccap - s->calls_cap) * sizeof(*c));
        s->calls = c; s->calls_cap = ccap;
    }
    if (index >= s->ncalls) s->ncalls = index + 1;
    return &s->calls[index];
}

static void parse_tcall(struct Stream *s, struct json_object *tcall) {
    struct json_object *tmp, *func;
    int idx = 0;
    if (json_object_object_get_ex(tcall, "index", &tmp) && json_object_is_type(tmp, json_type_int)) idx = json_object_get_int(tmp);
    if (idx < 0 || idx > 32) return;
    struct ToolCallAcc *call = ensure_call(s, idx);
    if (!call) return;

    if (json_object_object_get_ex(tcall, "id", &tmp) && json_object_is_type(tmp, json_type_string)) {
        free(call->id);
        call->id = strdup(json_object_get_string(tmp));
    }
    if (!json_object_object_get_ex(tcall, "function", &func)) return;
    if (json_object_object_get_ex(func, "name", &tmp) && json_object_is_type(tmp, json_type_string)) {
        free(call->name);
        call->name = strdup(json_object_get_string(tmp));
    }
    if (json_object_object_get_ex(func, "arguments", &tmp) && json_object_is_type(tmp, json_type_string)) {
        const char* arg = json_object_get_string(tmp);
        if (arg && *arg) {
            size_t n = strlen(arg);
            if (call->arglen + n + 1 >  call->argcap) {
                size_t newcap = call->argcap ? call->argcap * 2 : 256;
                while (newcap < call->arglen + n + 1) newcap *= 2;
                char* p = realloc(call->args, newcap);
                if (!p) return;
                call->args = p; call->argcap = newcap;
            }
            memcpy(call->args + call->arglen, arg, n);
            call->arglen += n;
            call->args[call->arglen] = '\0';
        }
    }
}

static void stream_free(struct Stream *s) {
    free(s->line);
    free(s->ans);
    for (int i = 0; i < s->ncalls; i++) {
        free(s->calls[i].id);
        free(s->calls[i].name);
        free(s->calls[i].args);
    }
    free(s->calls);
    free(s->rsng);
    memset(s, 0, sizeof(*s));
}

static void set_title(int used, double tps) {
    int pct = config.n_ctx > 0 ? (used * 100) / config.n_ctx : 0;

    if (tps > 0.0) {
        printf("\033]0;llorch | %.1fk/%dk (%d%%) | %.1f t/s\007",
               used / 1000.0, config.n_ctx / 1000, pct, tps);
    } else {
        printf("\033]0;llorch | %.1fk/%dk (%d%%)\007",
               used / 1000.0, config.n_ctx / 1000, pct);
    }
    fflush(stdout);
}


static size_t cbstream(char *buf, size_t size, size_t count, void *stream) {
    if (gen_abort) return 0;
    struct Stream *s = stream;
    size_t total = size * count;

    for (size_t i = 0; i < total; i++) {
        if (buf[i] != '\n') {
            if (s->llen + 2 > s->lcap) {
                size_t newcap = s->lcap ? s->lcap * 2 : 256;
                char *p = realloc(s->line, newcap);
                if (!p) return 0;
                s->line = p; s->lcap = newcap;
            }
            s->line[s->llen++] = buf[i];
            s->line[s->llen] = '\0';
            continue;
        }

        if (s->llen && s->line[s->llen-1] == '\r') s->line[--s->llen] = '\0';
        char *ln = s->line ? s->line : "";

        if (strncmp(ln, "data:", 5) == 0) {
            char *p = ln + 5;
            if (*p == ' ') p++;

            struct json_object *root = NULL, *choices, *delta, *field;
            if (strcmp(p, "[DONE]") != 0) root = json_tokener_parse(p);
            if (root) {
                struct json_object *err;
                if (json_object_object_get_ex(root, "error", &err))
                    syserr("\n[SERVER] %s\n", json_object_to_json_string(err));
            }
            if (root && json_object_object_get_ex(root, "choices", &choices) && json_object_array_length(choices) > 0 && json_object_object_get_ex(json_object_array_get_idx(choices, 0), "delta", &delta)) {
                if (json_object_object_get_ex(delta, "reasoning_content", &field)) {
                    const char *v = json_object_get_string(field);
                    if (v && *v) {
                        if (!s->thinking) {
                            s->thinking = 1;
                        }
                        print(v, true);
                        size_t n = strlen(v);
                        if (s->rlen + n + 1 > s->rcap) {
                            size_t newcap = s->rcap ? s->rcap : 1024;
                            while (newcap < s->rlen + n + 1) newcap *= 2;
                            char *newp = realloc(s->rsng, newcap);
                            if (!newp) {
                                json_object_put(root);
                                return 0;
                            }
                            s->rsng = newp; s->rcap = newcap;
                        }
                        memcpy(s->rsng + s->rlen, v, n);
                        s->rlen += n; s->rsng[s->rlen] = '\0';
                    }
                }

                if (json_object_object_get_ex(delta, "content", &field)) {                   
                    const char *v = json_object_get_string(field);
                    if (v && *v) {
                        if (s->thinking) {
                            print("\n\n", true);
                            s->thinking = 0;
                        }
                        print(v, false);
                        size_t n = strlen(v);
                        if (s->alen + n + 1 > s->acap) {
                            size_t newcap = s->acap ? s->acap : 1024;
                            while (newcap < s->alen + n + 1) newcap *= 2;
                            char *newp = realloc(s->ans, newcap);
                            if (!newp) {
                                json_object_put(root);
                                return 0;
                            }
                            s->ans = newp; s->acap = newcap;
                        }
                        memcpy(s->ans + s->alen, v, n);
                        s->alen += n; s->ans[s->alen] = '\0';
                    }
                }

                if (json_object_object_get_ex(delta, "tool_calls", &field) && json_object_is_type(field, json_type_array)) {
                    int ntc = json_object_array_length(field);
                    for (int k = 0; k < ntc; k++) {
                        struct json_object *tc = json_object_array_get_idx(field, k);
                        if (json_object_is_type(tc, json_type_object))
                            parse_tcall(s, tc);
                    }
                }
            }
            struct json_object *timings = NULL;
            if (json_object_object_get_ex(root, "timings", &timings) && json_object_is_type(timings, json_type_object)) {
                struct json_object *jp = NULL, *jg = NULL, *jtps = NULL;
                int prompt_n = 0, pred_n = 0;
                double tps = 0.0;

                if (json_object_object_get_ex(timings, "prompt_n", &jp)) prompt_n = json_object_get_int(jp);
                if (json_object_object_get_ex(timings, "predicted_n", &jg)) pred_n = json_object_get_int(jg);
                if (json_object_object_get_ex(timings, "predicted_per_second", &jtps)) tps = json_object_get_double(jtps);

                set_title(prompt_n + pred_n, tps);
            }
            if (root) json_object_put(root);
        }
        s->llen = 0;
        if (s->line) s->line[0] = '\0';
    }
    return total;
}

void server_stop(void) {
    if (server_pid <= 0) return;
    int status;
    pid_t r = waitpid(server_pid, &status, WNOHANG);
    if (r == 0) {
        sysmsg("[WARN]: There is an old server on PID %d. Killing...\n", server_pid);
        kill(server_pid, SIGTERM);
        for (int k = 0; k < 10; k++) {
            struct timespec ts = {0, 100000000}; /* 100ms */
            nanosleep(&ts, NULL);
            r = waitpid(server_pid, &status, WNOHANG);
            if (r != 0) break;
        }
        if (r == 0) {
            kill(server_pid, SIGKILL);
            waitpid(server_pid, &status, 0);
        }
    }
    server_pid = -1;
}

sc load_model(char* args) {
    server_stop();
    if (!args || !*args) {
        syserr("[ERR]: Usage: /load <model name>\n");
        return ERR;
    }

    char *path = args;
    char *space = strchr(args, ' ');
    if (space) *space = '\0';

    char rpath[4096];
    if (path[0] == '~') {
        if (resolve(path, rpath, sizeof(rpath)) != 0) return ERR;
    } else if (path[0] == '/') {
        snprintf(rpath, sizeof(rpath), "%s", path);
    } else {
        snprintf(rpath, sizeof(rpath), "%s/%s.gguf", config.models_dir, path);
    }

    sysmsg("[MSG]: Loading model from %s...\n", rpath);
    if (access(rpath, R_OK) != 0) {
        syserr("[ERR]: Cannot reach %s: %s\n", rpath, strerror(errno));
        return ERR;
    }
    free(ModelName);
    ModelName = strdup(path);

    pid_t pid = fork();
    if (pid < 0) return ERR;
    if (pid == 0) {
        setpgid(0, 0);
        freopen("/tmp/llorch-server-out.log", "w", stdout);
        freopen("/tmp/llorch-server-err.log", "w", stderr);

        char port_str[16], ctx_str[16];
        snprintf(port_str, sizeof(port_str), "%d", config.port);
        snprintf(ctx_str, sizeof(ctx_str), "%d", config.n_ctx);

        char *args[64];
        int n = 0;
        args[n++] = "llama-server";
        args[n++] = "-m";     args[n++] = rpath;
        args[n++] = "--port"; args[n++] = port_str;
        args[n++] = "-c";     args[n++] = ctx_str;

        for (int i = 0; i < config.flags_count && n < 62; i++) if (config.server_flags[i]) args[n++] = config.server_flags[i];

        args[n] = NULL;
        execvp("llama-server", args);
        _exit(1);
    }

    server_pid = pid;
    for (int i = 0; i < 60; i++) {
        sleep(1);
        int status;
        if (waitpid(server_pid, &status, WNOHANG) == server_pid) {
            syserr("[ERR]: llama-server exited immediately (see /tmp/llorch-server-err.log)\n");
            server_pid = -1;
            return ERR;
        }
        CURL *curl = curl_easy_init();
        if (!curl) {
            syserr("[ERR]: Error while making curl request: %s\n", strerror(errno));
            return ERR;
        }
        char hch[256];
        snprintf(hch, sizeof(hch), "%s/health", config.server_url);
        curl_easy_setopt(curl, CURLOPT_URL, hch);
        curl_easy_setopt(curl, CURLOPT_NOBODY, 1L);
        long code = 0;
        CURLcode res = curl_easy_perform(curl);
        if (res == CURLE_OK) curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &code);
        else if (res == CURLE_COULDNT_CONNECT) code = 503;
        curl_easy_cleanup(curl);

        if (code == 200) {
            sysmsg("[MSG]: Server load succesfully on PID %d\n", server_pid);
            return OK;
        }
        if (code != 503) {
            syserr("[ERR]: Undefined status code while starting server: %d\n", code);
            server_stop();
            return ERR;
        }
    }
    server_stop();
    syserr("[ERR]: Server is not responding\n");
    return ERR;
}

static struct json_object *build_request(struct json_object *context) {
    struct json_object *root = json_object_new_object();
    json_object_object_add(root, "messages", context);
    json_object_object_add(root, "model", json_object_new_string(ModelName && *ModelName ? ModelName : "Model"));
    json_object_object_add(root, "stream", json_object_new_boolean(1));
    json_object_object_add(root, "timings_per_token", json_object_new_boolean(1));
    static const char *effort[] = {NULL, "xhigh", "medium", "low"};
    json_object *kw = json_object_new_object();
    if (think_mode == 0) json_object_object_add(kw, "enable_thinking", json_object_new_boolean(0));
    else json_object_object_add(kw, "reasoning_effort", json_object_new_string(effort[think_mode]));
    json_object_object_add(root, "chat_template_kwargs", kw);
    if (mode != MODE_CHAT) {
        json_object_object_add(root, "tools", tools_schema());
        json_object_object_add(root, "tool_choice", json_object_new_string("auto"));
    }
    return root;
}

static struct json_object *assistant_with_calls(struct Stream *st) {
    json_object *m = json_object_new_object();
    json_object_object_add(m, "role", json_object_new_string("assistant"));
    json_object_object_add(m, "content", json_object_new_string(st->ans && st->alen > 0 ? st->ans : ""));
    if (st->rsng && st->rlen > 0) json_object_object_add(m, "reasoning_content", json_object_new_string(st->rsng));
    json_object *arr = json_object_new_array();
    for (int i = 0; i < st->ncalls; i++) {
        struct ToolCallAcc *c = &st->calls[i];
        json_object *tc = json_object_new_object();
        json_object_object_add(tc, "id", json_object_new_string(c->id && c->id[0] ? c->id : ""));
        json_object_object_add(tc, "type", json_object_new_string("function"));
        json_object *fn = json_object_new_object();
        json_object_object_add(fn, "name", json_object_new_string(c->name && c->name[0] ? c->name : ""));
        json_object_object_add(fn, "arguments",
            json_object_new_string(c->args && c->args[0] ? c->args : "{}"));
        json_object_object_add(tc, "function", fn);
        json_object_array_add(arr, tc);
    }
    json_object_object_add(m, "tool_calls", arr);
    return m;
}

static CURLcode chat_perform(struct json_object *root, struct Stream *state) {
    const char *json_str = json_object_to_json_string_ext(root, JSON_C_TO_STRING_PLAIN);

    CURL *curl = curl_easy_init();
    if (!curl) {
        syserr("[ERR]: Failed to make curl request: %s\n", strerror(errno));
        return CURLE_FAILED_INIT;
    }

    struct curl_slist *headers = curl_slist_append(NULL, "Content-Type: application/json");
    if (config.api_key && config.api_key[0] != '\0') {
        char auth[512];
        snprintf(auth, sizeof(auth), "Authorization: Bearer %s", config.api_key);
        headers = curl_slist_append(headers, auth);
    }

    print_begin();

    char api[512];
    snprintf(api, sizeof(api), "%s/v1/chat/completions", config.server_url);
    curl_easy_setopt(curl, CURLOPT_URL, api);
    curl_easy_setopt(curl, CURLOPT_HTTPHEADER, headers);
    curl_easy_setopt(curl, CURLOPT_POSTFIELDS, json_str);
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, cbstream);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, state);
    curl_easy_setopt(curl, CURLOPT_NOPROGRESS, 0L);
    curl_easy_setopt(curl, CURLOPT_XFERINFOFUNCTION, cb_progress);

    struct termios tio_old, tio_new;
    int tio_ok = (tcgetattr(STDIN_FILENO, &tio_old) == 0);
    if (tio_ok) {
        tio_new = tio_old;
        tio_new.c_lflag &= ~(ECHO | ICANON);
        tcsetattr(STDIN_FILENO, TCSANOW, &tio_new);
    }

    gen_abort = 0;
    struct sigaction sa = {0}, old;
    sa.sa_handler = on_sigint;
    sigemptyset(&sa.sa_mask);
    sigaction(SIGINT, &sa, &old);

    CURLcode res = curl_easy_perform(curl);
    print_flush();

    sigaction(SIGINT, &old, NULL);
    if (tio_ok) tcsetattr(STDIN_FILENO, TCSANOW, &tio_old);
    tcflush(STDIN_FILENO, TCIFLUSH);

    curl_slist_free_all(headers);
    curl_easy_cleanup(curl);
    return res;
}

sc hchat(char *text) {
    if (server_pid <= 0 && !config.server_url_explicit && strncmp(config.server_url, "http://127.0.0.1:", 17) == 0) {
        sysmsg("[WRN]: Server isn't running. Use /load <ModelName>\n");
        return ERR;
    }

    if (messages == NULL) {
        chopen("NewChat");
        if (messages == NULL) messages = json_object_new_array();
    }

    chat_append("user", text);

    int max_iters = config.max_tool_iters > 0 ? config.max_tool_iters : 25;
    int tool_limit  = config.max_parallel_tools > 0 ? config.max_parallel_tools : 4;

    modelans();

    for (int iter = 0; iter < max_iters; iter++) {
        struct json_object *root = build_request(cut_context());
        struct Stream state = {0};

        CURLcode res = chat_perform(root, &state);
        int had_calls = state.ncalls > 0;

        sc code = OK;
        if (res != CURLE_OK && !gen_abort) {
            syserr("[ERR]: Error while performing curl request to model: %s\n", curl_easy_strerror(res));
            code = ERR;
        } else if (gen_abort) {
            const char *prefix = (state.ans && state.alen > 0) ? state.ans : "";
            const char *sep    = (state.ans && state.alen > 0) ? "\n\n" : "";

            size_t len = strlen(prefix) + strlen(sep) + 64;
            char *buf = malloc(len);
            if (buf) {
                snprintf(buf, len, "%s%s[WRN]: Answer aborted by user", prefix, sep);

                if (had_calls) {
                    json_object *m = assistant_with_calls(&state);
                    json_object_object_add(m, "content", json_object_new_string(buf));
                    chat_append_msg(m);

                    for (int i = 0; i < state.ncalls; i++) {
                        json_object *tm = json_object_new_object();
                        json_object_object_add(tm, "role", json_object_new_string("tool"));
                        json_object_object_add(tm, "tool_call_id", json_object_new_string(state.calls[i].id ? state.calls[i].id : ""));
                        json_object_object_add(tm, "content", json_object_new_string("[WRN]: Answer aborted by user"));
                        chat_append_msg(tm);
                    }
                } else {
                    json_object *m = json_object_new_object();
                    json_object_object_add(m, "role", json_object_new_string("assistant"));
                    json_object_object_add(m, "content", json_object_new_string(buf));
                    if (state.rsng && state.rlen > 0) {
                        json_object_object_add(m, "reasoning_content", json_object_new_string(state.rsng));
                    }
                    chat_append_msg(m);
                }
                free(buf);
            }

            print_flush();
            sysmsg("\n[WRN]: Answer aborted by user\n");
            stream_free(&state);
            code = ERR;
            json_object_put(root);
            return ERR;
        }
        if (code == OK) {
            if (had_calls) {
                chat_append_msg(assistant_with_calls(&state));

                for (int k = 0; k < state.ncalls; k++) {
                    struct ToolCallAcc *c = &state.calls[k];
                    if (!c->id || !*c->id) {
                        sysmsg("[WRN]: Skipping tool call with empty ID\n");
                        continue;
                    }
                    const char *name = c->name && c->name[0] ? c->name : "?";
                    char *result;
                    if (k < tool_limit) {
                        sysmsg("\n── ⚙ [%s] %s\n", name, c->args && c->args[0] ? c->args : "{}");
                        result = tool_execute(name, c->args);
                    } else {
                        result = strdup("[ERR]: Too many tool calls in one turn, rest skipped");
                    }

                    json_object *tmsg = json_object_new_object();
                    json_object_object_add(tmsg, "role", json_object_new_string("tool"));
                    json_object_object_add(tmsg, "tool_call_id", json_object_new_string(c->id && c->id[0] ? c->id : ""));
                    json_object_object_add(tmsg, "name", json_object_new_string(name));
                    json_object_object_add(tmsg, "content", json_object_new_string(result ? result : "[ERR]: Out of memory"));
                    
                    json_object *meta = json_object_new_object();
                    json_object *jargs = json_tokener_parse(c->args && c->args[0] ? c->args : "{}");
                    if (!jargs || !json_object_is_type(jargs, json_type_object)) {
                        json_object_put(jargs);
                        jargs = json_object_new_string(c->args && c->args[0] ? c->args : "{}");
                    }
                    json_object_object_add(meta, "args", jargs);
                    json_object_object_add(meta, "tool", json_object_new_string(name));
                    json_object_object_add(tmsg, "meta", meta);

                    free(result);
                    chat_append_msg(tmsg);
                }
            } else if ((state.ans && state.alen > 0) || (state.rsng && state.rlen > 0)) {
                json_object *m = json_object_new_object();
                json_object_object_add(m, "role", json_object_new_string("assistant"));
                json_object_object_add(m, "content",
                    json_object_new_string(state.ans && state.alen > 0 ? state.ans : ""));
                if (state.rsng && state.rlen > 0) {
                    json_object_object_add(m, "reasoning_content", json_object_new_string(state.rsng));
                }
                chat_append_msg(m);
            }
        }

        stream_free(&state);
        json_object_put(root);
        if (code != OK) return code;
        if (!had_calls) return OK;
    }

    syserr("[ERR]: Tool iteration limit (%d) reached. Agent stopped\n", max_iters);
    return OK;
}

void chat_append_msg(struct json_object *msg) {
    json_object_array_add(messages, msg);

    char file_path[4096];
    snprintf(file_path, sizeof(file_path), "%s/%s.jsonl", config.chats_dir,
             ChatName && *ChatName ? ChatName : "NewChat");
    FILE *f = fopen(file_path, "a");
    if (f) {
        fprintf(f, "%s\n", json_object_to_json_string_ext(msg, JSON_C_TO_STRING_PLAIN));
        fclose(f);
    }
}

void chat_append(const char *role, const char *content) {
    json_object *msg = json_object_new_object();
    json_object_object_add(msg, "role", json_object_new_string(role));
    json_object_object_add(msg, "content", json_object_new_string(content ? content : ""));
    chat_append_msg(msg);
}

static int msg_tokens(struct json_object *msg, bool include_rsng) {
    int t = 4;
    struct json_object *jc = NULL;
    if (json_object_object_get_ex(msg, "content", &jc) && json_object_is_type(jc, json_type_string)) t += (int)strlen(json_object_get_string(jc)) / 3;
    if (include_rsng) {
        struct json_object *jr = NULL;
        if (json_object_object_get_ex(msg, "reasoning_content", &jr) && json_object_is_type(jr, json_type_string)) t += (int)strlen(json_object_get_string(jr)) / 3;
    }
    struct json_object *jt = NULL;
    if (json_object_object_get_ex(msg, "tool_calls", &jt)) t += (int)strlen(json_object_to_json_string(jt)) / 3;
    return t;
}

static const char *msg_role(struct json_object *msg) {
    struct json_object *jr = NULL;
    if (!json_object_object_get_ex(msg, "role", &jr) || !json_object_is_type(jr, json_type_string))
        return NULL;
    return json_object_get_string(jr);
}

struct json_object *cut_context(void) {
    struct json_object *out = json_object_new_array();
    if (!messages) return out;
    int n = json_object_array_length(messages);
    int budget = config.n_ctx - config.reserve - 512;
    if (budget < 1024) budget = 1024;

    int i = 0;
    while (i < n) {
        const char *role = msg_role(json_object_array_get_idx(messages, i));
        if (!role || strcmp(role, "system") != 0) break;
        json_object_array_add(out, json_object_get(json_object_array_get_idx(messages, i)));
        i++;
    }

    int start = n;
    int used = 0;
    int j = n - 1;
    bool after_last_user = true;
    while (j >= i) {
        const char *role = msg_role(json_object_array_get_idx(messages, j));
        int gstart = j;
        int tokens = msg_tokens(json_object_array_get_idx(messages, j), after_last_user);

        if (role && !strcmp(role, "tool")) {
            int k = j - 1;
            while (k >= i) {
                const char *r2 = msg_role(json_object_array_get_idx(messages, k));
                if (r2 && !strcmp(r2, "tool")) {
                    tokens += msg_tokens(json_object_array_get_idx(messages, k), after_last_user);
                    k--;
                } else break;
            }
            if (k < i) break;
            tokens += msg_tokens(json_object_array_get_idx(messages, k), after_last_user);
            gstart = k;
        }

        if (used + tokens > budget) break;
        used += tokens;
        start = gstart;
        if (role && !strcmp(role, "user")) after_last_user = false;
        j = gstart - 1;
    }

    if (start == n && n > i) {
        const char *role = msg_role(json_object_array_get_idx(messages, n - 1));
        if (!role || strcmp(role, "tool") != 0) start = n - 1;
    }

    for (int k = start; k < n; k++)
        json_object_array_add(out, json_object_get(json_object_array_get_idx(messages, k)));

    return out;
}
