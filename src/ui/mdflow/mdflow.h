#ifndef MDFLOW_H
#define MDFLOW_H

typedef struct mdflow_tag mdflow_t;

typedef enum {
    MDFLOW_THEME_DEFAULT = 0,
    MDFLOW_THEME_TERM_256
} mdflow_theme_t;

typedef struct {
    mdflow_theme_t theme;
    int plain;
    int osc8;
} mdflow_config_t;

mdflow_t* mdflow_open(int term_width, const mdflow_config_t* config, void (*output)(const char* str, int size, void* userdata), void* userdata);
int mdflow_write(mdflow_t* mf, const char* data, int len);
int mdflow_close(mdflow_t* mf);
#endif
