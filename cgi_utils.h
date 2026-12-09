#ifndef CGI_UTILS_H
#define CGI_UTILS_H

#include <stddef.h>
#include <stdio.h>

#define MAX_CGI_PARAMS   64
#define MAX_PARAM_KEY    64
#define MAX_PARAM_VAL    2048
#define MAX_BODY_BYTES   (1024 * 1024)

typedef struct {
    char key[MAX_PARAM_KEY];
    char value[MAX_PARAM_VAL];
} CgiParam;

typedef struct {
    char method[16];
    char content_type[128];
    char cookie[2048];
    char csrf_header[128];
    CgiParam params[MAX_CGI_PARAMS];
    size_t param_count;
} CgiRequest;

/* Parse CGI environment and stdin into CgiRequest. Returns 0 on success, -1 on invalid request. */
int cgi_parse_request(CgiRequest *req, char *err_buf, size_t err_sz);

/* Lookup parameter by key (returns NULL if missing). */
const char *cgi_get_param(const CgiRequest *req, const char *key);

/* Extract cookie value by name from req->cookie. Returns 0 if found, -1 if not found. */
int cgi_get_cookie(const CgiRequest *req, const char *name, char *out, size_t out_sz);

/* String & validation helpers */
void cgi_trim(char *s);
int cgi_strcasecmp(const char *a, const char *b);
int cgi_validate_id(const char *s, char *out, size_t out_sz);
int cgi_validate_text(const char *s, char *out, size_t out_sz, int required);
int cgi_parse_int(const char *s, int *out);
int cgi_parse_double(const char *s, double *out);
int cgi_validate_date(const char *s);
int cgi_validate_month(const char *s);

/* Escaping & response helpers */
void cgi_html_escape(const char *src, char *dst, size_t dst_sz);
void cgi_json_print_str(FILE *out, const char *s);
void cgi_send_headers(int status_code, const char *status_text,
                      const char *content_type, const char *set_cookie);
void cgi_send_error(int status_code, const char *status_text, const char *message);

#endif /* CGI_UTILS_H */
