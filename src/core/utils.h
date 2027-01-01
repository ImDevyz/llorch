#pragma once

typedef enum {
    OK = 0,
    ERR = 1,
    QUIT = 2
} sc;

sc pexit(char* args);
sc think(char* args);
void mkdir_p(const char *path);
sc resolve(const char *path, char *out, int out_size);
