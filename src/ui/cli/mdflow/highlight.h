#ifndef MD_FLOW_HIGHLIGHT_H
#define MD_FLOW_HIGHLIGHT_H

#define HL_STYLE_PLAIN    0
#define HL_STYLE_KEYWORD  1
#define HL_STYLE_PUNCT    2
#define HL_STYLE_STRING   3
#define HL_STYLE_COMMENT  4

typedef void (*HL_TOKEN_FN)(void* userdata, int style, const char* text, int len);

typedef struct MD_HL_STATE_tag {
    int token_type;
    int prev1;
    int prev2;
    int last_token_type;
    int lag1;
    int lag2;
    int lag3;
    char* token;
    int token_len;
    int token_cap;
    char carry[3];
    int carry_len;
} MD_HL_STATE;

void hl_reset(MD_HL_STATE* state);
void hl_release(MD_HL_STATE* state);
int hl_feed(MD_HL_STATE* state, const char* text, int len, HL_TOKEN_FN emit, void* userdata);
int hl_finish(MD_HL_STATE* state, HL_TOKEN_FN emit, void* userdata);
void hl_scan(const char* text, int len, HL_TOKEN_FN emit, void* userdata);
int hl_lang_supported(const char* lang, int len);

#endif
