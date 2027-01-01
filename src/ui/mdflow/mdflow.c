#include "mdflow.h"
#include "md4cs-ansi.h"

#include <stdlib.h>
#include <string.h>


struct mdflow_tag {
    MD_ANSI_RENDERER* renderer;
    MD_PARSER_CTX*    stream_ctx;
    MD_PARSER         parser;
};

mdflow_t* mdflow_open(int term_width, const mdflow_config_t* config, void (*output)(const char* str, int size, void* userdata), void* userdata) {
    mdflow_config_t effective;
    const MD_ANSI_THEME* theme;
    mdflow_t* mf;

    effective.theme = MDFLOW_THEME_DEFAULT;
    effective.plain = 0;
    effective.osc8 = 1;
    if(config != NULL)
        effective = *config;

    switch(effective.theme) {
        case MDFLOW_THEME_DEFAULT:
            theme = md_ansi_default_theme();
            break;
        case MDFLOW_THEME_TERM_256:
            theme = md_ansi_term_256_theme();
            break;
        default:
            return NULL;
    }

    mf = (mdflow_t*) calloc(1, sizeof(mdflow_t));
    if(mf == NULL) return NULL;
    mf->renderer = md_ansi_renderer_create(theme, output, userdata);
    if(mf->renderer == NULL) {
        free(mf);
        return NULL;
    }

    if(term_width > 0) md_ansi_set_term_width(mf->renderer, term_width);
    md_ansi_renderer_set_plain_mode(mf->renderer, effective.plain);
    md_ansi_renderer_set_osc8(mf->renderer, effective.osc8);

    memset(&mf->parser, 0, sizeof(MD_PARSER));
    mf->parser.abi_version = 0;

    mf->parser.flags = MD_DIALECT_GITHUB | MD_FLAG_HIGHLIGHT;
    mf->parser.enter_block = md_ansi_enter_block;
    mf->parser.leave_block = md_ansi_leave_block;
    mf->parser.enter_span  = md_ansi_enter_span;
    mf->parser.leave_span  = md_ansi_leave_span;
    mf->parser.text        = md_ansi_text;

    if(md_stream_init(&mf->parser, (void*) mf->renderer, &mf->stream_ctx) != 0) {
        md_ansi_renderer_destroy(mf->renderer);
        free(mf);
        return NULL;
    }
    return mf;
}


int mdflow_write(mdflow_t* mf, const char* data, int len) {
    if(mf == NULL) return -1;
    if(len < 0 || (len > 0 && data == NULL)) return -1;
    return md_stream_feed(mf->stream_ctx, (const MD_CHAR*) data, (MD_SIZE) len);
}


int mdflow_close(mdflow_t* mf) {
    int ret;
    if(mf == NULL) return 0;

    ret = md_stream_flush(mf->stream_ctx);
    md_stream_finish(mf->stream_ctx);
    md_ansi_renderer_destroy(mf->renderer);
    free(mf);

    return ret;
}
