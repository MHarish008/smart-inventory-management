#define _CRT_SECURE_NO_WARNINGS
#include "cgi_utils.h"

#include <ctype.h>
#include <errno.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#endif

static void set_param(CgiRequest *req, const char *key, const char *val) {
    if (!req || !key || !*key) return;

    for (size_t i = 0; i < req->param_count; ++i) {
        if (strcmp(req->params[i].key, key) == 0) {
            snprintf(req->params[i].value, sizeof(req->params[i].value), "%s", val ? val : "");
            return;
        }
    }
    if (req->param_count >= MAX_CGI_PARAMS) return;

    snprintf(req->params[req->param_count].key, MAX_PARAM_KEY, "%s", key);
    snprintf(req->params[req->param_count].value, MAX_PARAM_VAL, "%s", val ? val : "");
    req->param_count++;
}

static int hex_val(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

static void url_decode(const char *src, char *dst, size_t dst_sz) {
    size_t i = 0;
    if (!src || !dst || dst_sz == 0) return;

    while (*src && i + 1 < dst_sz) {
        if (*src == '+') {
            dst[i++] = ' ';
            src++;
        } else if (*src == '%' && src[1] && src[2]) {
            int hi = hex_val(src[1]);
            int lo = hex_val(src[2]);
            if (hi >= 0 && lo >= 0) {
                char ch = (char)((hi << 4) | lo);
                if (ch != '\0') dst[i++] = ch;
                src += 3;
            } else {
                dst[i++] = *src++;
            }
        } else {
            dst[i++] = *src++;
        }
    }
    dst[i] = '\0';
}

static void parse_urlencoded(CgiRequest *req, const char *data) {
    if (!data || !*data) return;

    const char *p = data;
    while (*p) {
        const char *amp = strchr(p, '&');
        size_t pair_len = amp ? (size_t)(amp - p) : strlen(p);

        if (pair_len > 0 && pair_len < MAX_PARAM_KEY + MAX_PARAM_VAL + 4) {
            char pair[MAX_PARAM_KEY + MAX_PARAM_VAL + 4];
            memcpy(pair, p, pair_len);
            pair[pair_len] = '\0';

            char *eq = strchr(pair, '=');
            char raw_k[MAX_PARAM_KEY];
            char raw_v[MAX_PARAM_VAL];
            char dec_k[MAX_PARAM_KEY];
            char dec_v[MAX_PARAM_VAL];

            if (eq) {
                *eq = '\0';
                snprintf(raw_k, sizeof(raw_k), "%s", pair);
                snprintf(raw_v, sizeof(raw_v), "%s", eq + 1);
            } else {
                snprintf(raw_k, sizeof(raw_k), "%s", pair);
                raw_v[0] = '\0';
            }

            url_decode(raw_k, dec_k, sizeof(dec_k));
            url_decode(raw_v, dec_v, sizeof(dec_v));
            cgi_trim(dec_k);
            if (dec_k[0] != '\0') {
                set_param(req, dec_k, dec_v);
            }
        }

        if (!amp) break;
        p = amp + 1;
    }
}

static const char *skip_ws(const char *p) {
    while (*p && (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n')) p++;
    return p;
}

static int parse_json_string(const char **pp, char *out, size_t out_sz) {
    const char *p = *pp;
    if (*p != '"') return -1;
    p++;
    size_t i = 0;

    while (*p && *p != '"') {
        unsigned char c = (unsigned char)*p;
        if (c == '\\') {
            p++;
            if (!*p) return -1;
            char decoded = *p;
            switch (*p) {
                case '"':  decoded = '"'; break;
                case '\\': decoded = '\\'; break;
                case '/':  decoded = '/'; break;
                case 'b':  decoded = '\b'; break;
                case 'f':  decoded = '\f'; break;
                case 'n':  decoded = '\n'; break;
                case 'r':  decoded = '\r'; break;
                case 't':  decoded = '\t'; break;
                case 'u': {
                    if (p[1] && p[2] && p[3] && p[4]) {
                        int d0 = hex_val(p[1]), d1 = hex_val(p[2]),
                            d2 = hex_val(p[3]), d3 = hex_val(p[4]);
                        if (d0 >= 0 && d1 >= 0 && d2 >= 0 && d3 >= 0) {
                            int code = (d0 << 12) | (d1 << 8) | (d2 << 4) | d3;
                            decoded = (code > 0 && code < 128) ? (char)code : '?';
                            p += 4;
                        } else {
                            return -1;
                        }
                    } else {
                        return -1;
                    }
                    break;
                }
                default: return -1;
            }
            if (i + 1 < out_sz) out[i++] = decoded;
            p++;
        } else if (c < 0x20) {
            return -1;
        } else {
            if (i + 1 < out_sz) out[i++] = (char)c;
            p++;
        }
    }

    if (*p != '"') return -1;
    out[i] = '\0';
    *pp = p + 1;
    return 0;
}

static int parse_json_flat_object(CgiRequest *req, const char *body) {
    const char *p = skip_ws(body);
    if (*p != '{') return -1;
    p = skip_ws(p + 1);
    if (*p == '}') return 0;

    while (*p) {
        char key[MAX_PARAM_KEY];
        char val[MAX_PARAM_VAL];

        p = skip_ws(p);
        if (parse_json_string(&p, key, sizeof(key)) != 0) return -1;
        p = skip_ws(p);
        if (*p != ':') return -1;
        p = skip_ws(p + 1);

        if (*p == '"') {
            if (parse_json_string(&p, val, sizeof(val)) != 0) return -1;
        } else if (strncmp(p, "true", 4) == 0) {
            snprintf(val, sizeof(val), "true");
            p += 4;
        } else if (strncmp(p, "false", 5) == 0) {
            snprintf(val, sizeof(val), "false");
            p += 5;
        } else if (strncmp(p, "null", 4) == 0) {
            val[0] = '\0';
            p += 4;
        } else {
            const char *start = p;
            while (*p && *p != ',' && *p != '}' && !isspace((unsigned char)*p)) {
                p++;
            }
            size_t len = (size_t)(p - start);
            if (len == 0 || len >= sizeof(val)) return -1;
            memcpy(val, start, len);
            val[len] = '\0';
        }

        cgi_trim(key);
        if (key[0] != '\0') {
            set_param(req, key, val);
        }

        p = skip_ws(p);
        if (*p == ',') {
            p++;
            continue;
        }
        if (*p == '}') {
            p = skip_ws(p + 1);
            return (*p == '\0') ? 0 : -1;
        }
        return -1;
    }
    return -1;
}

int cgi_parse_request(CgiRequest *req, char *err_buf, size_t err_sz) {
    if (!req) return -1;
    memset(req, 0, sizeof(*req));

    const char *method = getenv("REQUEST_METHOD");
    const char *qs = getenv("QUERY_STRING");
    const char *ct = getenv("CONTENT_TYPE");
    const char *cl = getenv("CONTENT_LENGTH");
    const char *cookie = getenv("HTTP_COOKIE");
    const char *csrf = getenv("HTTP_X_CSRF_TOKEN");

    snprintf(req->method, sizeof(req->method), "%s", method ? method : "GET");
    snprintf(req->content_type, sizeof(req->content_type), "%s", ct ? ct : "");
    snprintf(req->cookie, sizeof(req->cookie), "%s", cookie ? cookie : "");
    snprintf(req->csrf_header, sizeof(req->csrf_header), "%s", csrf ? csrf : "");

    if (strcmp(req->method, "GET") != 0 &&
        strcmp(req->method, "POST") != 0 &&
        strcmp(req->method, "PUT") != 0 &&
        strcmp(req->method, "DELETE") != 0 &&
        strcmp(req->method, "HEAD") != 0) {
        if (err_buf) snprintf(err_buf, err_sz, "Unsupported HTTP method");
        return -1;
    }

    if (qs && *qs) {
        parse_urlencoded(req, qs);
    }

    if ((strcmp(req->method, "POST") == 0 ||
         strcmp(req->method, "PUT") == 0 ||
         strcmp(req->method, "DELETE") == 0) && cl && *cl) {
        char *endptr = NULL;
        errno = 0;
        long content_len = strtol(cl, &endptr, 10);
        if (errno != 0 || endptr == cl || *endptr != '\0' ||
            content_len < 0 || content_len > MAX_BODY_BYTES) {
            if (err_buf) snprintf(err_buf, err_sz, "Invalid Content-Length");
            return -1;
        }

        if (content_len > 0) {
#ifdef _WIN32
            _setmode(0, _O_BINARY);
#endif
            char *body = malloc((size_t)content_len + 1);
            if (!body) {
                if (err_buf) snprintf(err_buf, err_sz, "Out of memory");
                return -1;
            }
            size_t total = 0;
            while (total < (size_t)content_len) {
                size_t n = fread(body + total, 1, (size_t)content_len - total, stdin);
                if (n == 0) break;
                total += n;
            }
            body[total] = '\0';

            if (strstr(req->content_type, "application/json") != NULL) {
                if (parse_json_flat_object(req, body) != 0) {
                    free(body);
                    if (err_buf) snprintf(err_buf, err_sz, "Malformed JSON request body");
                    return -1;
                }
            } else {
                parse_urlencoded(req, body);
            }
            free(body);
        }
    }

    return 0;
}

const char *cgi_get_param(const CgiRequest *req, const char *key) {
    if (!req || !key) return NULL;
    for (size_t i = 0; i < req->param_count; ++i) {
        if (strcmp(req->params[i].key, key) == 0) {
            return req->params[i].value;
        }
    }
    return NULL;
}

int cgi_get_cookie(const CgiRequest *req, const char *name, char *out, size_t out_sz) {
    if (!req || !name || !*name || !out || out_sz == 0) return -1;
    out[0] = '\0';
    size_t name_len = strlen(name);
    const char *p = req->cookie;

    while (*p) {
        while (*p == ' ' || *p == ';') p++;
        if (!*p) break;

        const char *semi = strchr(p, ';');
        size_t seg_len = semi ? (size_t)(semi - p) : strlen(p);

        if (seg_len > name_len + 1 &&
            strncmp(p, name, name_len) == 0 &&
            p[name_len] == '=') {
            const char *val_start = p + name_len + 1;
            size_t val_len = seg_len - (name_len + 1);
            if (val_len >= out_sz) val_len = out_sz - 1;
            memcpy(out, val_start, val_len);
            out[val_len] = '\0';
            cgi_trim(out);
            return 0;
        }

        if (!semi) break;
        p = semi + 1;
    }
    return -1;
}

void cgi_trim(char *s) {
    if (!s) return;
    char *start = s;
    while (*start && isspace((unsigned char)*start)) start++;
    if (start != s) {
        memmove(s, start, strlen(start) + 1);
    }
    size_t len = strlen(s);
    while (len > 0 && isspace((unsigned char)s[len - 1])) {
        s[--len] = '\0';
    }
}

int cgi_strcasecmp(const char *a, const char *b) {
    if (!a || !b) return (a == b) ? 0 : (a ? 1 : -1);
    while (*a && *b) {
        int ca = tolower((unsigned char)*a);
        int cb = tolower((unsigned char)*b);
        if (ca != cb) return ca - cb;
        a++;
        b++;
    }
    return tolower((unsigned char)*a) - tolower((unsigned char)*b);
}

int cgi_validate_id(const char *s, char *out, size_t out_sz) {
    if (!s || !out || out_sz < 2) return -1;
    char buf[MAX_PARAM_VAL];
    snprintf(buf, sizeof(buf), "%s", s);
    cgi_trim(buf);

    size_t len = strlen(buf);
    if (len == 0 || len >= out_sz) return -1;

    for (size_t i = 0; i < len; ++i) {
        unsigned char c = (unsigned char)buf[i];
        if (!isalnum(c) && c != '-' && c != '_') {
            return -1;
        }
    }
    snprintf(out, out_sz, "%s", buf);
    return 0;
}

int cgi_validate_text(const char *s, char *out, size_t out_sz, int required) {
    if (!out || out_sz == 0) return -1;
    out[0] = '\0';
    if (!s) return required ? -1 : 0;

    char buf[MAX_PARAM_VAL];
    snprintf(buf, sizeof(buf), "%s", s);
    cgi_trim(buf);

    size_t len = strlen(buf);
    if (len == 0) return required ? -1 : 0;
    if (len >= out_sz) return -1;

    for (size_t i = 0; i < len; ++i) {
        unsigned char c = (unsigned char)buf[i];
        if (c < 0x20 || c == 0x7F) {
            return -1;
        }
    }
    snprintf(out, out_sz, "%s", buf);
    return 0;
}

int cgi_parse_int(const char *s, int *out) {
    if (!s || !out) return -1;
    char buf[64];
    snprintf(buf, sizeof(buf), "%s", s);
    cgi_trim(buf);
    if (buf[0] == '\0') return -1;

    char *endptr = NULL;
    errno = 0;
    long val = strtol(buf, &endptr, 10);
    if (errno != 0 || endptr == buf || *endptr != '\0') return -1;
    if (val < -1000000000L || val > 1000000000L) return -1;
    *out = (int)val;
    return 0;
}

int cgi_parse_double(const char *s, double *out) {
    if (!s || !out) return -1;
    char buf[64];
    snprintf(buf, sizeof(buf), "%s", s);
    cgi_trim(buf);
    if (buf[0] == '\0') return -1;

    char *endptr = NULL;
    errno = 0;
    double val = strtod(buf, &endptr);
    if (errno != 0 || endptr == buf || *endptr != '\0' || !isfinite(val)) {
        return -1;
    }
    *out = val;
    return 0;
}

int cgi_validate_date(const char *s) {
    if (!s || strlen(s) != 10) return -1;
    for (int i = 0; i < 10; ++i) {
        if (i == 4 || i == 7) {
            if (s[i] != '-') return -1;
        } else if (!isdigit((unsigned char)s[i])) {
            return -1;
        }
    }
    return 0;
}

int cgi_validate_month(const char *s) {
    if (!s || strlen(s) != 7) return -1;
    for (int i = 0; i < 7; ++i) {
        if (i == 4) {
            if (s[i] != '-') return -1;
        } else if (!isdigit((unsigned char)s[i])) {
            return -1;
        }
    }
    return 0;
}

void cgi_html_escape(const char *src, char *dst, size_t dst_sz) {
    if (!dst || dst_sz == 0) return;
    if (!src) {
        dst[0] = '\0';
        return;
    }
    size_t i = 0;
    while (*src && i + 1 < dst_sz) {
        const char *rep = NULL;
        switch (*src) {
            case '&':  rep = "&amp;"; break;
            case '<':  rep = "&lt;"; break;
            case '>':  rep = "&gt;"; break;
            case '"':  rep = "&quot;"; break;
            case '\'': rep = "&#39;"; break;
            default: break;
        }
        if (rep) {
            size_t rlen = strlen(rep);
            if (i + rlen >= dst_sz) break;
            memcpy(dst + i, rep, rlen);
            i += rlen;
        } else {
            dst[i++] = *src;
        }
        src++;
    }
    dst[i] = '\0';
}

void cgi_json_print_str(FILE *out, const char *s) {
    fputc('"', out);
    if (s) {
        for (const unsigned char *p = (const unsigned char *)s; *p; ++p) {
            unsigned char c = *p;
            switch (c) {
                case '"':  fputs("\\\"", out); break;
                case '\\': fputs("\\\\", out); break;
                case '\b': fputs("\\b", out); break;
                case '\f': fputs("\\f", out); break;
                case '\n': fputs("\\n", out); break;
                case '\r': fputs("\\r", out); break;
                case '\t': fputs("\\t", out); break;
                case '<':  fputs("\\u003c", out); break;
                case '>':  fputs("\\u003e", out); break;
                default:
                    if (c < 0x20) {
                        fprintf(out, "\\u%04x", (unsigned int)c);
                    } else {
                        fputc((int)c, out);
                    }
                    break;
            }
        }
    }
    fputc('"', out);
}

void cgi_send_headers(int status_code, const char *status_text,
                      const char *content_type, const char *set_cookie) {
#ifdef _WIN32
    _setmode(1, _O_BINARY);
#endif
    printf("Status: %d %s\r\n", status_code, status_text ? status_text : "OK");
    printf("Content-Type: %s\r\n",
           content_type ? content_type : "application/json; charset=utf-8");
    printf("Cache-Control: no-store, no-cache, must-revalidate\r\n");
    printf("X-Content-Type-Options: nosniff\r\n");
    if (set_cookie && *set_cookie) {
        printf("Set-Cookie: %s\r\n", set_cookie);
    }
    printf("\r\n");
}

void cgi_send_error(int status_code, const char *status_text, const char *message) {
    cgi_send_headers(status_code, status_text, "application/json; charset=utf-8", NULL);
    fputs("{\"success\":false,\"error\":", stdout);
    cgi_json_print_str(stdout, message ? message : "Request failed");
    fputs("}\n", stdout);
}
