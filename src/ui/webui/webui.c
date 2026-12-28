#include "ui.h"
#include "server.h"
#include "commands.h"
#include "config.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>
#include <unistd.h>
#include <signal.h>
#include <errno.h>
#include <dirent.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <json-c/json.h>

#define PORT 8080
#define STATIC_DIR "src/ui/webui/static"

static int g_srv = -1;
static int g_active = -1;
static volatile sig_atomic_t g_run = 1;

extern char *ModelName;
extern char *ChatName;
extern cfg config;

/* ── send helpers ─────────────────────── */

static void raw(int fd, const char *s)
{
    if (!s) return;
    size_t n = strlen(s);
    while (n) {
        ssize_t w = send(fd, s, n, 0);
        if (w <= 0) break;
        s += w; n -= w;
    }
}

static void http_json(int fd, int code, const char *body)
{
    const char *r = code == 200 ? "OK"
                       : code == 404 ? "Not Found"
                       : code == 405 ? "Method Not Allowed"
                       : "Error";
    char h[256];
    snprintf(h, sizeof h,
        "HTTP/1.1 %d %s\r\nContent-Length: %zu\r\nConnection: close\r\n\r\n",
        code, r, strlen(body));
    raw(fd, h);
    raw(fd, body);
}

static void ndjson_start(int fd)
{
    raw(fd, "HTTP/1.1 200 OK\r\n"
            "Content-Type: application/x-ndjson\r\n"
            "Connection: close\r\n\r\n");
    g_active = fd;
}

static void ndjson_end(int fd)
{
    char h[256];
    snprintf(h, sizeof h, "{\"kind\":\"end\"}\n");
    raw(fd, h);
    g_active = -1;
}

/* ── ui.h functions ───────────────────── */

void print(const char *text, bool is_think)
{
    if (g_active < 0) return;
    char buf[8192];
    int n = snprintf(buf, sizeof buf,
        "{\"kind\":\"token\",\"text\":\"%s\",\"think\":%d}\n",
        text, is_think ? 1 : 0);
    if (n > 0) write(g_active, buf, n);
}

void print_chat(void)
{
    int n = json_object_array_length(messages);
    for (int i = 0; i < n; i++) {
        json_object *item = json_object_array_get_idx(messages, i);
        json_object *jr, *jc;
        json_object_object_get_ex(item, "role", &jr);
        json_object_object_get_ex(item, "content", &jc);
        const char *role = json_object_get_string(jr);
        const char *content = json_object_get_string(jc);
        if (!role || !content) continue;
        char buf[8192];
        int len = snprintf(buf, sizeof buf,
            "{\"kind\":\"history\",\"role\":\"%s\",\"text\":\"%s\"}\n",
            role, content);
        if (len > 0 && g_active >= 0) write(g_active, buf, len);
    }
}

void modelans(void)
{
    if (g_active < 0) return;
    raw(g_active, "{\"kind\":\"modelans\"}\n");
}

void print_flush(void)
{
    if (g_active >= 0) raw(g_active, "{\"kind\":\"flush\"}\n");
}

void sysmsg(const char *text, ...)
{
    char buf[2048];
    va_list ap;
    va_start(ap, text);
    vsnprintf(buf, sizeof buf, text, ap);
    va_end(ap);
    fprintf(stderr, "[sysmsg] %s\n", buf);
    if (g_active >= 0) {
        char out[2200];
        snprintf(out, sizeof out, "{\"kind\":\"sysmsg\",\"text\":\"%s\"}\n", buf);
        raw(g_active, out);
    }
}

void syserr(const char *text, ...)
{
    char buf[2048];
    va_list ap;
    va_start(ap, text);
    vsnprintf(buf, sizeof buf, text, ap);
    va_end(ap);
    fprintf(stderr, "[syserr] %s\n", buf);
    if (g_active >= 0) {
        char out[2200];
        snprintf(out, sizeof out, "{\"kind\":\"syserr\",\"text\":\"%s\"}\n", buf);
        raw(g_active, out);
    }
}

/* ── static file ──────────────────────── */

static void send_file(int fd, const char *path)
{
    char full[512];
    snprintf(full, sizeof full, "%s/%s", STATIC_DIR, path);
    FILE *f = fopen(full, "rb");
    if (!f) { http_json(fd, 404, "{\"error\":\"not found\"}"); return; }

    fseek(f, 0, SEEK_END);
    long sz = ftell(f);
    rewind(f);

    const char *ct = "application/octet-stream";
    if (strstr(path, ".html")) ct = "text/html; charset=utf-8";
    else if (strstr(path, ".css"))  ct = "text/css; charset=utf-8";
    else if (strstr(path, ".js"))   ct = "text/javascript; charset=utf-8";

    char h[256];
    snprintf(h, sizeof h,
        "HTTP/1.1 200 OK\r\nContent-Type: %s\r\nContent-Length: %ld\r\nConnection: close\r\n\r\n",
        ct, sz);
    raw(fd, h);

    char buf[4096];
    size_t rd;
    while ((rd = fread(buf, 1, sizeof buf, f)) > 0)
        raw(fd, buf);

    fclose(f);
}

/* ── request parse ────────────────────── */

static const char *strcasestr_hdr(const char *hay, const char *needle)
{
    size_t n = strlen(needle);
    if (!n) return hay;
    for (const char *p = hay; *p; p++) {
        size_t i = 0;
        while (i < n) {
            char a = p[i], b = needle[i];
            if (a >= 'a' && a <= 'z') a -= 32;
            if (b >= 'a' && b <= 'z') b -= 32;
            if (a != b) break;
            i++;
        }
        if (i == n) return p;
    }
    return NULL;
}

static int read_req(int fd, char *method, char *path, char *body, size_t bsz)
{
    char hdr[65536];
    size_t total = 0;
    hdr[0] = 0;

    while (total < sizeof hdr - 1) {
        if (strstr(hdr, "\r\n\r\n")) break;
        ssize_t n = read(fd, hdr + total, sizeof hdr - 1 - total);
        if (n <= 0) return -1;
        total += n;
    }
    hdr[total] = 0;

    char *end = strstr(hdr, "\r\n\r\n");
    if (!end) return -1;

    char *sp = strchr(hdr, ' ');
    if (!sp) return -1;

    size_t ml = sp - hdr;
    if (ml >= 8) return -1;
    memcpy(method, hdr, ml);
    method[ml] = 0;

    char *ps = sp + 1;
    char *pe = strchr(ps, ' ');
    if (!pe || pe > end) pe = end;
    char *q = strchr(ps, '?');
    if (q && q < pe) pe = q;

    size_t pl = pe - ps;
    if (pl >= 256) return -1;
    memcpy(path, ps, pl);
    path[pl] = 0;

    long clen = 0;
    const char *p = hdr;
    while (p && *p) {
        const char *m = strcasestr_hdr(p, "Content-Length:");
        if (!m) break;
        const char *v = m + 15;
        while (*v == ' ') v++;
        clen = strtol(v, 0, 10);
        break;
    }
    if (clen < 0) clen = 0;
    if (clen > (long)bsz) return -1;

    size_t bstart = (size_t)(end - hdr) + 4;
    size_t have = (total > bstart) ? total - bstart : 0;
    if (have > (size_t)clen) have = clen;
    if (have) memcpy(body, hdr + bstart, have);

    while (have < (size_t)clen) {
        ssize_t n = read(fd, body + have, clen - have);
        if (n <= 0) return -1;
        have += n;
    }
    body[have] = 0;
    return 0;
}

static char *json_get(const char *body, const char *key)
{
    if (!body || body[0] != '{') return NULL;
    json_object *o = json_tokener_parse(body);
    if (!o) return NULL;
    json_object *v;
    const char *s = NULL;
    if (json_object_object_get_ex(o, key, &v))
        s = json_object_get_string(v);
    char *r = s ? strdup(s) : NULL;
    json_object_put(o);
    return r;
}

/* ── routes ───────────────────────────── */

static void handle(int fd, const char *method, const char *path, const char *body)
{
    /* static */
    if (!strcmp(path, "/") || !strcmp(path, "/index.html")) { send_file(fd, "index.html"); return; }
    if (!strcmp(path, "/style.css")) { send_file(fd, "style.css"); return; }
    if (!strcmp(path, "/app.js")) { send_file(fd, "app.js"); return; }

    /* GET endpoints */
    if (!strcmp(path, "/api/status")) {
        if (strcmp(method, "GET")) { http_json(fd, 405, "{\"error\":\"GET only\"}"); return; }
        char buf[256];
        snprintf(buf, sizeof buf,
            "{\"chat\":\"%s\",\"model\":\"%s\"}",
            ChatName ? ChatName : "", ModelName ? ModelName : "");
        http_json(fd, 200, buf);
        return;
    }

    if (!strcmp(path, "/api/models")) {
        if (strcmp(method, "GET")) { http_json(fd, 405, "{\"error\":\"GET only\"}"); return; }
        DIR *d = opendir(config.models_dir);
        char *arr = malloc(4096);
        int o = 0;
        arr[o++] = '[';
        if (d) {
            struct dirent *e;
            int first = 1;
            while ((e = readdir(d))) {
                if (e->d_name[0] == '.' || !strstr(e->d_name, ".gguf")) continue;
                if (!first) arr[o++] = ',';
                first = 0;
                o += snprintf(arr + o, 4096 - o, "\"%s\"", e->d_name);
            }
            closedir(d);
        }
        arr[o++] = ']';
        char resp[4096];
        snprintf(resp, sizeof resp, "{\"models\":%s}", arr);
        free(arr);
        http_json(fd, 200, resp);
        return;
    }

    if (!strcmp(path, "/api/chats")) {
        if (strcmp(method, "GET")) { http_json(fd, 405, "{\"error\":\"GET only\"}"); return; }
        DIR *d = opendir(config.chats_dir);
        char *arr = malloc(4096);
        int o = 0;
        arr[o++] = '[';
        if (d) {
            struct dirent *e;
            int first = 1;
            while ((e = readdir(d))) {
                if (e->d_name[0] == '.' || !strstr(e->d_name, ".jsonl")) continue;
                if (!first) arr[o++] = ',';
                first = 0;
                o += snprintf(arr + o, 4096 - o, "\"%s\"", e->d_name);
            }
            closedir(d);
        }
        arr[o++] = ']';
        char resp[4096];
        snprintf(resp, sizeof resp, "{\"chats\":%s}", arr);
        free(arr);
        http_json(fd, 200, resp);
        return;
    }

    /* POST NDJSON endpoints */
    if (strcmp(method, "POST")) { http_json(fd, 405, "{\"error\":\"POST only\"}"); return; }

    if (g_active >= 0) { http_json(fd, 503, "{\"error\":\"busy\"}"); return; }

    ndjson_start(fd);

    if (!strcmp(path, "/api/load")) {
        char *p = json_get(body, "path");
        if (!p) { raw(fd, "{\"kind\":\"syserr\",\"text\":\"path required\"}\n"); }
        else { load_model(p, NULL); free(p); }
    }
    else if (!strcmp(path, "/api/open")) {
        char *p = json_get(body, "name");
        if (!p) { raw(fd, "{\"kind\":\"syserr\",\"text\":\"name required\"}\n"); }
        else { chopen(p, NULL); free(p); }
    }
    else if (!strcmp(path, "/api/mkchat")) {
        char *p = json_get(body, "name");
        if (!p) { raw(fd, "{\"kind\":\"syserr\",\"text\":\"name required\"}\n"); }
        else { mkchat(p, NULL); free(p); }
    }
    else if (!strcmp(path, "/api/rmchat")) {
        char *p = json_get(body, "name");
        if (!p) { raw(fd, "{\"kind\":\"syserr\",\"text\":\"name required\"}\n"); }
        else { rmchat(p, NULL); free(p); }
    }
    else if (!strcmp(path, "/api/chat")) {
        char *p = json_get(body, "message");
        if (!p) { raw(fd, "{\"kind\":\"syserr\",\"text\":\"message required\"}\n"); }
        else { hchat(p); free(p); }
    }
    else if (!strcmp(path, "/api/think")) {
        char *p = json_get(body, "level");
        if (!p) { raw(fd, "{\"kind\":\"syserr\",\"text\":\"level required\"}\n"); }
        else { think(p, NULL); free(p); }
    }
    else if (!strcmp(path, "/api/sysprompt")) {
        char *p = json_get(body, "text");
        if (!p) { raw(fd, "{\"kind\":\"syserr\",\"text\":\"text required\"}\n"); }
        else { sysprompt(p, NULL); free(p); }
    }
    else if (!strcmp(path, "/api/addmodel")) {
        char *p = json_get(body, "path");
        char *n = json_get(body, "name");
        if (!p || !n) { raw(fd, "{\"kind\":\"syserr\",\"text\":\"path+name required\"}\n"); }
        else { addmodel(p, n); free(p); free(n); }
    }
    else if (!strcmp(path, "/api/history")) {
        print_chat();
    }
    else {
        raw(fd, "{\"kind\":\"syserr\",\"text\":\"unknown endpoint\"}\n");
    }

    ndjson_end(fd);
}

/* ── main ─────────────────────────────── */

static void on_sig(int s) { (void)s; g_run = 0; }

void ui_start(void)
{
    signal(SIGINT, on_sig);
    signal(SIGTERM, on_sig);

    g_srv = socket(AF_INET, SOCK_STREAM, 0);
    if (g_srv < 0) { syserr("socket: %s", strerror(errno)); return; }

    int yes = 1;
    setsockopt(g_srv, SOL_SOCKET, SO_REUSEADDR, &yes, sizeof yes);

    struct sockaddr_in a;
    memset(&a, 0, sizeof a);
    a.sin_family = AF_INET;
    a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    a.sin_port = htons(PORT);

    if (bind(g_srv, (struct sockaddr *)&a, sizeof a)) { syserr("bind: %s", strerror(errno)); return; }
    if (listen(g_srv, 8)) { syserr("listen: %s", strerror(errno)); return; }

    sysmsg("webui: http://127.0.0.1:%d", PORT);

    while (g_run) {
        int fd = accept(g_srv, NULL, NULL);
        if (fd < 0) {
            if (!g_run) break;
            continue;
        }

        char method[8], path[256], body[16384];
        if (read_req(fd, method, path, body, sizeof body) == 0)
            handle(fd, method, path, body);
        else
            http_json(fd, 400, "{\"error\":\"bad request\"}");

        close(fd);
    }

    if (g_active >= 0) close(g_active);
    close(g_srv);
}
