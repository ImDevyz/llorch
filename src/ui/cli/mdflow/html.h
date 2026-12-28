#ifndef MD_FLOW_HTML_H
#define MD_FLOW_HTML_H

#define HTML_TAG_UNKNOWN   0
#define HTML_TAG_A         1
#define HTML_TAG_STRONG    2
#define HTML_TAG_B         3
#define HTML_TAG_EM        4
#define HTML_TAG_I         5
#define HTML_TAG_CODE      6
#define HTML_TAG_KBD       7
#define HTML_TAG_BR        8
#define HTML_TAG_IMG       9
#define HTML_TAG_DEL      10

typedef struct {
    int type;
    int is_closer;
    char href[512];
    int href_len;
    char src[512];
    int src_len;
    char alt[256];
    int alt_len;
} HTML_TAG_INFO;


typedef struct {
    int in_cdata;
    int in_comment;
    int in_pi;
    int in_decl;
} HTML_SCAN_STATE;

#define HTML_EVENT_TEXT      1
#define HTML_EVENT_ENTITY    2
#define HTML_EVENT_TAG       3
#define HTML_EVENT_CDATA     4
#define HTML_EVENT_PI        5
#define HTML_EVENT_DECL      6

typedef void (*HTML_EVENT_FN)(void* userdata, int event,
                              const char* text, int size,
                              const HTML_TAG_INFO* tag);

void html_parse_tag(const char* text, int size, HTML_TAG_INFO* info);

int html_attr_decode(const char* src, int len, char* dst, int dst_size);

void html_scan(const char* text, int size, HTML_SCAN_STATE* state,
               HTML_EVENT_FN emit, void* userdata);

#endif
