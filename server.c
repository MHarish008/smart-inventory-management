#define _CRT_SECURE_NO_WARNINGS
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <direct.h>
typedef SOCKET sock_t;
#define CLOSESOCK closesocket
#define INVALID_SOCK INVALID_SOCKET
#else
#include <arpa/inet.h>
#include <netinet/in.h>
#include <signal.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>
typedef int sock_t;
#define CLOSESOCK close
#define INVALID_SOCK (-1)
#endif

#define DEFAULT_PORT 10000
#define MAX_REQ_BUF  (1024 * 1024 + 16384)

static const char *get_mime_type(const char *path) {
    const char *ext = strrchr(path, '.');
    if (!ext) return "application/octet-stream";
    if (strcmp(ext, ".html") == 0) return "text/html; charset=utf-8";
    if (strcmp(ext, ".css") == 0)  return "text/css; charset=utf-8";
    if (strcmp(ext, ".js") == 0)   return "application/javascript; charset=utf-8";
    if (strcmp(ext, ".json") == 0) return "application/json; charset=utf-8";
    if (strcmp(ext, ".svg") == 0)  return "image/svg+xml";
    if (strcmp(ext, ".png") == 0)  return "image/png";
    if (strcmp(ext, ".jpg") == 0 || strcmp(ext, ".jpeg") == 0) return "image/jpeg";
    if (strcmp(ext, ".ico") == 0)  return "image/x-icon";
    return "application/octet-stream";
}

static int send_all(sock_t s, const char *buf, size_t len) {
    size_t sent = 0;
    while (sent < len) {
#ifdef _WIN32
        int n = send(s, buf + sent, (int)(len - sent), 0);
#else
        ssize_t n = send(s, buf + sent, len - sent, 0);
#endif
        if (n <= 0) return -1;
        sent += (size_t)n;
    }
    return 0;
}

static void send_simple_response(sock_t s, int code, const char *status,
                                 const char *ct, const char *body) {
    char hdr[512];
    size_t blen = body ? strlen(body) : 0;
    int hlen = snprintf(hdr, sizeof(hdr),
        "HTTP/1.1 %d %s\r\n"
        "Content-Type: %s\r\n"
        "Content-Length: %lu\r\n"
        "Connection: close\r\n\r\n",
        code, status, ct, (unsigned long)blen);
    send_all(s, hdr, (size_t)hlen);
    if (blen > 0) send_all(s, body, blen);
}

static int find_header_ci(const char *headers, const char *name, char *out, size_t out_sz) {
    size_t nlen = strlen(name);
    const char *p = headers;
    out[0] = '\0';

    while (*p) {
        const char *eol = strstr(p, "\r\n");
        size_t line_len = eol ? (size_t)(eol - p) : strlen(p);
        if (line_len == 0) break;

        if (line_len > nlen + 1) {
            int match = 1;
            for (size_t i = 0; i < nlen; ++i) {
                if (tolower((unsigned char)p[i]) != tolower((unsigned char)name[i])) {
                    match = 0;
                    break;
                }
            }
            if (match && p[nlen] == ':') {
                const char *val = p + nlen + 1;
                while (val < p + line_len && (*val == ' ' || *val == '\t')) val++;
                size_t vlen = (size_t)((p + line_len) - val);
                if (vlen >= out_sz) vlen = out_sz - 1;
                memcpy(out, val, vlen);
                out[vlen] = '\0';
                return 0;
            }
        }
        if (!eol) break;
        p = eol + 2;
    }
    return -1;
}

static void serve_static(sock_t client, const char *url_path) {
    char rel[512];
    if (strcmp(url_path, "/") == 0) {
        snprintf(rel, sizeof(rel), "index.html");
    } else {
        const char *p = (*url_path == '/') ? url_path + 1 : url_path;
        snprintf(rel, sizeof(rel), "%s", p);
    }

    if (strstr(rel, "..") != NULL || strchr(rel, '\\') != NULL || strchr(rel, ':') != NULL) {
        send_simple_response(client, 403, "Forbidden", "text/plain", "Forbidden");
        return;
    }

    char full_path[768];
    snprintf(full_path, sizeof(full_path), "frontend/%s", rel);

    FILE *fp = fopen(full_path, "rb");
    if (!fp) {
        send_simple_response(client, 404, "Not Found", "text/plain", "404 Not Found");
        return;
    }

    fseek(fp, 0, SEEK_END);
    long fsize = ftell(fp);
    fseek(fp, 0, SEEK_SET);
    if (fsize < 0 || fsize > 10 * 1024 * 1024) {
        fclose(fp);
        send_simple_response(client, 500, "Internal Server Error", "text/plain", "File read error");
        return;
    }

    char *buf = malloc((size_t)fsize + 1);
    if (!buf) {
        fclose(fp);
        send_simple_response(client, 500, "Internal Server Error", "text/plain", "Out of memory");
        return;
    }
    size_t nread = fread(buf, 1, (size_t)fsize, fp);
    fclose(fp);

    char hdr[512];
    int hlen = snprintf(hdr, sizeof(hdr),
        "HTTP/1.1 200 OK\r\n"
        "Content-Type: %s\r\n"
        "Content-Length: %lu\r\n"
        "Cache-Control: no-cache\r\n"
        "Connection: close\r\n\r\n",
        get_mime_type(full_path), (unsigned long)nread);
    send_all(client, hdr, (size_t)hlen);
    if (nread > 0) send_all(client, buf, nread);
    free(buf);
}

static void forward_cgi_output(sock_t client, const char *raw, size_t raw_len) {
    const char *sep = NULL;
    size_t sep_len = 0;
    for (size_t i = 0; i + 3 < raw_len; ++i) {
        if (raw[i] == '\r' && raw[i + 1] == '\n' &&
            raw[i + 2] == '\r' && raw[i + 3] == '\n') {
            sep = raw + i;
            sep_len = 4;
            break;
        }
    }
    if (!sep) {
        for (size_t i = 0; i + 5 < raw_len; ++i) {
            if (raw[i] == '\r' && raw[i + 1] == '\r' && raw[i + 2] == '\n' &&
                raw[i + 3] == '\r' && raw[i + 4] == '\r' && raw[i + 5] == '\n') {
                sep = raw + i;
                sep_len = 6;
                break;
            }
        }
    }
    if (!sep) {
        for (size_t i = 0; i + 1 < raw_len; ++i) {
            if (raw[i] == '\n' && raw[i + 1] == '\n') {
                sep = raw + i;
                sep_len = 2;
                break;
            }
        }
    }

    if (!sep) {
        send_simple_response(client, 502, "Bad Gateway", "text/plain",
                             "Malformed CGI response");
        return;
    }

    size_t cgi_hdr_len = (size_t)(sep - raw);
    const char *body = sep + sep_len;
    size_t body_len = raw_len - (size_t)(body - raw);

    char status_line[128] = "200 OK";
    char *filtered_hdrs = malloc(cgi_hdr_len + 128);
    if (!filtered_hdrs) return;
    filtered_hdrs[0] = '\0';

    char *hdr_copy = malloc(cgi_hdr_len + 1);
    memcpy(hdr_copy, raw, cgi_hdr_len);
    hdr_copy[cgi_hdr_len] = '\0';

    char *line = hdr_copy;
    while (line && *line) {
        char *next = strstr(line, "\n");
        if (next) *next++ = '\0';
        size_t llen = strlen(line);
        if (llen > 0 && line[llen - 1] == '\r') line[--llen] = '\0';

        if (llen > 0) {
            if (strncmp(line, "Status:", 7) == 0) {
                const char *s = line + 7;
                while (*s == ' ') s++;
                snprintf(status_line, sizeof(status_line), "%s", s);
            } else {
                strcat(filtered_hdrs, line);
                strcat(filtered_hdrs, "\r\n");
            }
        }
        line = next;
    }
    free(hdr_copy);

    char cors_hdrs[512] = "";
    const char *cors_origin = getenv("CORS_ORIGIN");
    if (cors_origin && *cors_origin && strcmp(cors_origin, "*") != 0) {
        snprintf(cors_hdrs, sizeof(cors_hdrs),
                 "Access-Control-Allow-Origin: %s\r\n"
                 "Access-Control-Allow-Credentials: true\r\n"
                 "Access-Control-Allow-Headers: Content-Type, X-CSRF-Token\r\n"
                 "Access-Control-Allow-Methods: GET, POST, PUT, DELETE, OPTIONS\r\n"
                 "Vary: Origin\r\n",
                 cors_origin);
    }

    char http_head[4608];
    int n = snprintf(http_head, sizeof(http_head),
        "HTTP/1.1 %s\r\n%s%sContent-Length: %lu\r\nConnection: close\r\n\r\n",
        status_line, filtered_hdrs, cors_hdrs, (unsigned long)body_len);
    free(filtered_hdrs);

    send_all(client, http_head, (size_t)n);
    if (body_len > 0) send_all(client, body, body_len);
}

static void append_env_var(char *env_block, size_t cap, size_t *pos,
                           const char *k, const char *v) {
    if (*pos + 4 >= cap) return;
    int w = snprintf(env_block + *pos, cap - *pos - 2, "%s=%s", k, v ? v : "");
    if (w > 0 && *pos + (size_t)w + 2 < cap) {
        *pos += (size_t)w + 1;
    }
}

static void execute_cgi(sock_t client, const char *method, const char *query,
                        const char *headers, const char *body, size_t body_len) {
    char content_type[256] = "";
    char cookie[2048] = "";
    char csrf[128] = "";
    char xfp[32] = "";
    char content_len_str[32];

    find_header_ci(headers, "Content-Type", content_type, sizeof(content_type));
    find_header_ci(headers, "Cookie", cookie, sizeof(cookie));
    find_header_ci(headers, "X-CSRF-Token", csrf, sizeof(csrf));
    find_header_ci(headers, "X-Forwarded-Proto", xfp, sizeof(xfp));
    snprintf(content_len_str, sizeof(content_len_str), "%lu", (unsigned long)body_len);

#ifdef _WIN32
    char cgi_exe[256] = "cgi-bin\\inventory.cgi";
    if (GetFileAttributesA(cgi_exe) == INVALID_FILE_ATTRIBUTES) {
        snprintf(cgi_exe, sizeof(cgi_exe), "cgi-bin\\inventory.exe");
    }
    if (GetFileAttributesA(cgi_exe) == INVALID_FILE_ATTRIBUTES) {
        snprintf(cgi_exe, sizeof(cgi_exe), "backend\\inventory.cgi");
    }

    /* Build isolated environment block for child CGI process */
    char env_block[8192];
    size_t pos = 0;
    const char *sys_path = getenv("PATH");
    const char *sys_root = getenv("SystemRoot");
    const char *data_dir = getenv("INVENTORY_DATA_DIR");

    append_env_var(env_block, sizeof(env_block), &pos, "GATEWAY_INTERFACE", "CGI/1.1");
    append_env_var(env_block, sizeof(env_block), &pos, "REQUEST_METHOD", method);
    append_env_var(env_block, sizeof(env_block), &pos, "QUERY_STRING", query);
    append_env_var(env_block, sizeof(env_block), &pos, "CONTENT_LENGTH", content_len_str);
    append_env_var(env_block, sizeof(env_block), &pos, "CONTENT_TYPE", content_type);
    append_env_var(env_block, sizeof(env_block), &pos, "HTTP_COOKIE", cookie);
    append_env_var(env_block, sizeof(env_block), &pos, "HTTP_X_CSRF_TOKEN", csrf);
    append_env_var(env_block, sizeof(env_block), &pos, "HTTP_X_FORWARDED_PROTO", xfp);
    if (data_dir && *data_dir) {
        append_env_var(env_block, sizeof(env_block), &pos, "INVENTORY_DATA_DIR", data_dir);
    }
    append_env_var(env_block, sizeof(env_block), &pos, "PATH", sys_path ? sys_path : "");
    append_env_var(env_block, sizeof(env_block), &pos, "SystemRoot", sys_root ? sys_root : "C:\\Windows");
    env_block[pos] = '\0';

    SECURITY_ATTRIBUTES sa;
    sa.nLength = sizeof(sa);
    sa.lpSecurityDescriptor = NULL;
    sa.bInheritHandle = TRUE;

    HANDLE in_rd = NULL, in_wr = NULL, out_rd = NULL, out_wr = NULL;
    if (!CreatePipe(&in_rd, &in_wr, &sa, 0) || !CreatePipe(&out_rd, &out_wr, &sa, 0)) {
        send_simple_response(client, 500, "Internal Server Error", "text/plain", "Pipe creation failed");
        return;
    }
    SetHandleInformation(in_wr, HANDLE_FLAG_INHERIT, 0);
    SetHandleInformation(out_rd, HANDLE_FLAG_INHERIT, 0);

    STARTUPINFOA si;
    PROCESS_INFORMATION pi;
    memset(&si, 0, sizeof(si));
    memset(&pi, 0, sizeof(pi));
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESTDHANDLES;
    si.hStdInput = in_rd;
    si.hStdOutput = out_wr;
    si.hStdError = out_wr;

    if (!CreateProcessA(cgi_exe, NULL, NULL, NULL, TRUE, CREATE_NO_WINDOW,
                        env_block, NULL, &si, &pi)) {
        CloseHandle(in_rd); CloseHandle(in_wr);
        CloseHandle(out_rd); CloseHandle(out_wr);
        send_simple_response(client, 500, "Internal Server Error", "text/plain",
                             "Failed to execute CGI binary");
        return;
    }

    CloseHandle(in_rd);
    CloseHandle(out_wr);

    if (body && body_len > 0) {
        size_t written = 0;
        while (written < body_len) {
            DWORD chunk = 0;
            if (!WriteFile(in_wr, body + written, (DWORD)(body_len - written), &chunk, NULL) || chunk == 0) {
                break;
            }
            written += chunk;
        }
    }
    CloseHandle(in_wr);

    size_t cap = 65536, total = 0;
    char *out_buf = malloc(cap);
    for (;;) {
        if (total + 4096 > cap) {
            cap *= 2;
            char *tmp = realloc(out_buf, cap);
            if (!tmp) break;
            out_buf = tmp;
        }
        DWORD nread = 0;
        if (!ReadFile(out_rd, out_buf + total, 4096, &nread, NULL) || nread == 0) break;
        total += nread;
    }
    CloseHandle(out_rd);
    WaitForSingleObject(pi.hProcess, 10000);
    CloseHandle(pi.hProcess);
    CloseHandle(pi.hThread);

    forward_cgi_output(client, out_buf, total);
    free(out_buf);
#else
    int in_pipe[2], out_pipe[2];
    if (pipe(in_pipe) != 0 || pipe(out_pipe) != 0) {
        send_simple_response(client, 500, "Internal Server Error", "text/plain", "Pipe error");
        return;
    }

    pid_t pid = fork();
    if (pid < 0) {
        send_simple_response(client, 500, "Internal Server Error", "text/plain", "Fork error");
        return;
    }
    if (pid == 0) {
        dup2(in_pipe[0], STDIN_FILENO);
        dup2(out_pipe[1], STDOUT_FILENO);
        close(in_pipe[0]); close(in_pipe[1]);
        close(out_pipe[0]); close(out_pipe[1]);

        setenv("GATEWAY_INTERFACE", "CGI/1.1", 1);
        setenv("REQUEST_METHOD", method, 1);
        setenv("QUERY_STRING", query, 1);
        setenv("CONTENT_LENGTH", content_len_str, 1);
        setenv("CONTENT_TYPE", content_type, 1);
        setenv("HTTP_COOKIE", cookie, 1);
        setenv("HTTP_X_CSRF_TOKEN", csrf, 1);
        setenv("HTTP_X_FORWARDED_PROTO", xfp, 1);

        execl("cgi-bin/inventory.cgi", "inventory.cgi", (char *)NULL);
        execl("backend/inventory.cgi", "inventory.cgi", (char *)NULL);
        _exit(127);
    }

    close(in_pipe[0]);
    close(out_pipe[1]);
    if (body && body_len > 0) {
        size_t written = 0;
        while (written < body_len) {
            ssize_t w = write(in_pipe[1], body + written, body_len - written);
            if (w <= 0) break;
            written += (size_t)w;
        }
    }
    close(in_pipe[1]);

    size_t cap = 65536, total = 0;
    char *out_buf = malloc(cap);
    for (;;) {
        if (total + 4096 > cap) {
            cap *= 2;
            char *tmp = realloc(out_buf, cap);
            if (!tmp) break;
            out_buf = tmp;
        }
        ssize_t n = read(out_pipe[0], out_buf + total, 4096);
        if (n <= 0) break;
        total += (size_t)n;
    }
    close(out_pipe[0]);
    waitpid(pid, NULL, 0);

    forward_cgi_output(client, out_buf, total);
    free(out_buf);
#endif
}

static int map_rest_route(const char *path, const char *method,
                          const char *orig_query, char *out_query, size_t out_sz) {
    const char *action = NULL;
    if (strcmp(path, "/health") == 0 || strcmp(path, "/api/health") == 0) {
        action = "health";
    } else if (strcmp(path, "/api/auth/login") == 0) {
        action = "login";
    } else if (strcmp(path, "/api/auth/logout") == 0) {
        action = "logout";
    } else if (strcmp(path, "/api/auth/session") == 0) {
        action = "session_status";
    } else if (strcmp(path, "/api/auth/password") == 0) {
        action = "change_password";
    } else if (strcmp(path, "/api/dashboard") == 0) {
        action = "dashboard";
    } else if (strcmp(path, "/api/products") == 0) {
        if (strcmp(method, "GET") == 0) action = "products";
        else if (strcmp(method, "POST") == 0) action = "add_product";
        else if (strcmp(method, "PUT") == 0) action = "update_product";
        else if (strcmp(method, "DELETE") == 0) action = "delete_product";
    } else if (strcmp(path, "/api/stock/add") == 0) {
        action = "add_stock";
    } else if (strcmp(path, "/api/stock/reduce") == 0) {
        action = "reduce_stock";
    } else if (strcmp(path, "/api/stock/low") == 0) {
        action = "low_stock";
    } else if (strcmp(path, "/api/stock/logs") == 0) {
        action = "stock_logs";
    } else if (strcmp(path, "/api/sales") == 0) {
        action = (strcmp(method, "POST") == 0) ? "sell_product" : "sales_list";
    } else if (strcmp(path, "/api/invoices") == 0) {
        action = "invoice";
    } else if (strcmp(path, "/api/reports") == 0) {
        action = "reports";
    } else if (strcmp(path, "/api/revenue") == 0) {
        action = "revenue";
    } else if (strcmp(path, "/api/settings") == 0) {
        action = (strcmp(method, "POST") == 0 || strcmp(method, "PUT") == 0)
                 ? "save_settings" : "get_settings";
    }

    if (!action) return 0;

    if (orig_query && *orig_query) {
        snprintf(out_query, out_sz, "action=%s&%s", action, orig_query);
    } else {
        snprintf(out_query, out_sz, "action=%s", action);
    }
    return 1;
}

static void handle_options_preflight(sock_t client) {
    const char *cors_origin = getenv("CORS_ORIGIN");
    char hdr[640];
    if (cors_origin && *cors_origin && strcmp(cors_origin, "*") != 0) {
        snprintf(hdr, sizeof(hdr),
                 "HTTP/1.1 204 No Content\r\n"
                 "Access-Control-Allow-Origin: %s\r\n"
                 "Access-Control-Allow-Credentials: true\r\n"
                 "Access-Control-Allow-Headers: Content-Type, X-CSRF-Token\r\n"
                 "Access-Control-Allow-Methods: GET, POST, PUT, DELETE, OPTIONS\r\n"
                 "Vary: Origin\r\n"
                 "Content-Length: 0\r\nConnection: close\r\n\r\n",
                 cors_origin);
    } else {
        snprintf(hdr, sizeof(hdr),
                 "HTTP/1.1 204 No Content\r\n"
                 "Content-Length: 0\r\nConnection: close\r\n\r\n");
    }
    send_all(client, hdr, strlen(hdr));
}

static void handle_client(sock_t client) {
#ifdef _WIN32
    DWORD tv = 10000;
    setsockopt(client, SOL_SOCKET, SO_RCVTIMEO, (const char *)&tv, sizeof(tv));
    setsockopt(client, SOL_SOCKET, SO_SNDTIMEO, (const char *)&tv, sizeof(tv));
#else
    struct timeval tv;
    tv.tv_sec = 10;
    tv.tv_usec = 0;
    setsockopt(client, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
    setsockopt(client, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));
#endif
    char *req = malloc(MAX_REQ_BUF);
    if (!req) {
        CLOSESOCK(client);
        return;
    }

    size_t total = 0;
    char *hdr_end = NULL;
    while (total < MAX_REQ_BUF - 1) {
#ifdef _WIN32
        int n = recv(client, req + total, (int)(MAX_REQ_BUF - 1 - total), 0);
#else
        ssize_t n = recv(client, req + total, MAX_REQ_BUF - 1 - total, 0);
#endif
        if (n <= 0) break;
        total += (size_t)n;
        req[total] = '\0';
        hdr_end = strstr(req, "\r\n\r\n");
        if (hdr_end) break;
    }

    if (!hdr_end) {
        free(req);
        CLOSESOCK(client);
        return;
    }

    size_t hdr_bytes = (size_t)(hdr_end - req) + 4;
    char cl_buf[32] = "";
    find_header_ci(req, "Content-Length", cl_buf, sizeof(cl_buf));
    size_t content_length = cl_buf[0] ? (size_t)strtoul(cl_buf, NULL, 10) : 0;
    if (content_length > 1024 * 1024) {
        send_simple_response(client, 413, "Payload Too Large", "text/plain", "Payload too large");
        free(req);
        CLOSESOCK(client);
        return;
    }

    while (total < hdr_bytes + content_length && total < MAX_REQ_BUF - 1) {
#ifdef _WIN32
        int n = recv(client, req + total, (int)(MAX_REQ_BUF - 1 - total), 0);
#else
        ssize_t n = recv(client, req + total, MAX_REQ_BUF - 1 - total, 0);
#endif
        if (n <= 0) break;
        total += (size_t)n;
    }
    req[total] = '\0';

    char method[16] = "", target[1024] = "";
    if (sscanf(req, "%15s %1023s", method, target) != 2) {
        send_simple_response(client, 400, "Bad Request", "text/plain", "Malformed HTTP request");
        free(req);
        CLOSESOCK(client);
        return;
    }

    char path[1024] = "", query[1024] = "";
    char *qmark = strchr(target, '?');
    if (qmark) {
        *qmark = '\0';
        snprintf(path, sizeof(path), "%s", target);
        snprintf(query, sizeof(query), "%s", qmark + 1);
    } else {
        snprintf(path, sizeof(path), "%s", target);
    }

    const char *body = req + hdr_bytes;
    size_t actual_body_len = total >= hdr_bytes ? total - hdr_bytes : 0;
    if (actual_body_len > content_length) actual_body_len = content_length;

    char mapped_query[1280];
    if (strcmp(method, "OPTIONS") == 0) {
        handle_options_preflight(client);
    } else if (strncmp(path, "/cgi-bin/inventory.cgi", 22) == 0) {
        execute_cgi(client, method, query, req, body, actual_body_len);
    } else if (map_rest_route(path, method, query, mapped_query, sizeof(mapped_query))) {
        execute_cgi(client, method, mapped_query, req, body, actual_body_len);
    } else if (strncmp(path, "/api/", 5) == 0) {
        send_simple_response(client, 404, "Not Found", "application/json; charset=utf-8",
                             "{\"success\":false,\"error\":\"API route not found\"}");
    } else {
        serve_static(client, path);
    }

    free(req);
    CLOSESOCK(client);
}

static void ensure_project_cwd(const char *argv0) {
    FILE *fp = fopen("frontend/index.html", "rb");
    if (fp) {
        fclose(fp);
        return;
    }
#ifdef _WIN32
    char exe_path[1024] = "";
    DWORD len = GetModuleFileNameA(NULL, exe_path, (DWORD)sizeof(exe_path) - 1);
    if (len > 0 && len < sizeof(exe_path)) {
        char *sep = strrchr(exe_path, '\\');
        if (sep) {
            *sep = '\0';
            _chdir(exe_path);
        }
    }
    (void)argv0;
#else
    if (argv0 && *argv0) {
        char dir[1024];
        snprintf(dir, sizeof(dir), "%s", argv0);
        char *sep = strrchr(dir, '/');
        if (sep) {
            *sep = '\0';
            if (chdir(dir) != 0) { /* ignore */ }
        }
    }
#endif
}

int main(int argc, char *argv[]) {
    ensure_project_cwd(argc > 0 ? argv[0] : NULL);
    int port = DEFAULT_PORT;
    const char *env_port = getenv("PORT");
    if (env_port && *env_port) {
        int p = atoi(env_port);
        if (p > 0 && p <= 65535) port = p;
    }
    if (argc > 1) {
        int p = atoi(argv[1]);
        if (p > 0 && p <= 65535) port = p;
    }

#ifdef _WIN32
    WSADATA wsa;
    if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0) {
        fprintf(stderr, "WSAStartup failed\n");
        return 1;
    }
#else
    signal(SIGPIPE, SIG_IGN);
#endif

    sock_t srv = socket(AF_INET, SOCK_STREAM, 0);
    if (srv == INVALID_SOCK) {
        fprintf(stderr, "Failed to create socket\n");
        return 1;
    }

    int opt = 1;
    setsockopt(srv, SOL_SOCKET, SO_REUSEADDR, (const char *)&opt, sizeof(opt));

    struct sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_ANY);
    addr.sin_port = htons((unsigned short)port);

    if (bind(srv, (struct sockaddr *)&addr, sizeof(addr)) != 0) {
        fprintf(stderr, "Failed to bind 0.0.0.0:%d\n", port);
        CLOSESOCK(srv);
        return 1;
    }
    if (listen(srv, 64) != 0) {
        fprintf(stderr, "Listen failed\n");
        CLOSESOCK(srv);
        return 1;
    }

    printf("Smart Inventory Management System (C HTTP + CGI Server)\n");
    printf("Listening on http://0.0.0.0:%d\n", port);
    printf("Routes: / (frontend), /health, /api/* (REST), /cgi-bin/inventory.cgi\n");
    fflush(stdout);

    for (;;) {
        sock_t client = accept(srv, NULL, NULL);
        if (client == INVALID_SOCK) continue;
        handle_client(client);
    }

    CLOSESOCK(srv);
#ifdef _WIN32
    WSACleanup();
#endif
    return 0;
}
