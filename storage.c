#define _CRT_SECURE_NO_WARNINGS
#include "storage.h"

#include <ctype.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>

#ifdef _WIN32
#include <direct.h>
#include <io.h>
#include <process.h>
#include <windows.h>
#define PATH_SEP '\\'
#define STAT_STRUCT struct _stat
#define STAT_FUNC _stat
#define S_ISDIR_MACRO(m) (((m) & _S_IFMT) == _S_IFDIR)
#else
#include <fcntl.h>
#include <sys/file.h>
#include <unistd.h>
#define PATH_SEP '/'
#define STAT_STRUCT struct stat
#define STAT_FUNC stat
#define S_ISDIR_MACRO(m) S_ISDIR(m)
#endif

typedef struct {
    uint32_t magic;
    uint32_t version;
    uint32_t count;
    uint32_t record_size;
} FileHeader;

static char g_data_dir[MAX_PATH_LEN] = "";
static int g_lock_depth = 0;

#ifdef _WIN32
static HANDLE g_lock_handle = INVALID_HANDLE_VALUE;
#else
static int g_lock_fd = -1;
#endif

static int dir_exists(const char *path) {
    STAT_STRUCT st;
    if (!path || !*path) return 0;
    if (STAT_FUNC(path, &st) != 0) return 0;
    return S_ISDIR_MACRO(st.st_mode);
}

static int file_exists(const char *path) {
    STAT_STRUCT st;
    if (!path || !*path) return 0;
    return STAT_FUNC(path, &st) == 0;
}

static void normalize_dir_path(char *path) {
    size_t len = strlen(path);
    while (len > 1 && (path[len - 1] == '/' || path[len - 1] == '\\')) {
        /* Preserve drive root like C:\ */
        if (len == 3 && path[1] == ':') break;
        path[--len] = '\0';
    }
}

static int try_set_data_dir(const char *candidate) {
    char resolved[MAX_PATH_LEN];
    if (!candidate || !*candidate) return 0;
    if (!dir_exists(candidate)) return 0;

#ifdef _WIN32
    DWORD len = GetFullPathNameA(candidate, (DWORD)sizeof(resolved), resolved, NULL);
    if (len == 0 || len >= sizeof(resolved)) return 0;
#else
    if (realpath(candidate, resolved) == NULL) return 0;
#endif
    normalize_dir_path(resolved);
    if (strlen(resolved) >= sizeof(g_data_dir)) return 0;
    snprintf(g_data_dir, sizeof(g_data_dir), "%s", resolved);
    return 1;
}

int storage_init(const char *argv0) {
    if (g_data_dir[0] != '\0') return 0;

    /* Check trusted server environment variable first (e.g. Render Persistent Disk) */
    const char *env_dir = getenv("INVENTORY_DATA_DIR");
    if (env_dir && *env_dir) {
        if (!dir_exists(env_dir)) {
#ifdef _WIN32
            _mkdir(env_dir);
#else
            mkdir(env_dir, 0755);
#endif
        }
        if (try_set_data_dir(env_dir)) return 0;
    }

    /* Check standard locations relative to CWD first */
    if (try_set_data_dir("data")) return 0;
    if (try_set_data_dir("../data")) return 0;
    if (try_set_data_dir("../../data")) return 0;

    /* Check relative to executable path (important when invoked via Apache/IIS CGI) */
    if (argv0 && *argv0) {
        char exe_dir[MAX_PATH_LEN];
        char cand[MAX_PATH_LEN];
        char *last_sep = NULL;

        snprintf(exe_dir, sizeof(exe_dir), "%s", argv0);
        for (char *p = exe_dir; *p; ++p) {
            if (*p == '/' || *p == '\\') last_sep = p;
        }
        if (last_sep) {
            *last_sep = '\0';
            snprintf(cand, sizeof(cand), "%s%cdata", exe_dir, PATH_SEP);
            if (try_set_data_dir(cand)) return 0;

            snprintf(cand, sizeof(cand), "%s%c..%cdata", exe_dir, PATH_SEP, PATH_SEP);
            if (try_set_data_dir(cand)) return 0;

            snprintf(cand, sizeof(cand), "%s%c..%c..%cdata", exe_dir, PATH_SEP, PATH_SEP, PATH_SEP);
            if (try_set_data_dir(cand)) return 0;
        }
    }

    /* Fallback: create ./data in working directory */
#ifdef _WIN32
    _mkdir("data");
#else
    mkdir("data", 0755);
#endif
    if (try_set_data_dir("data")) return 0;
    return -1;
}

const char *storage_get_data_dir(void) {
    if (g_data_dir[0] == '\0') {
        storage_init(NULL);
    }
    return g_data_dir;
}

static int is_allowed_filename(const char *filename) {
    static const char *const allowed[] = {
        "products.dat",
        "sales.dat",
        "stock_log.dat",
        "settings.dat",
        "users.dat",
        "sessions.dat",
        ".inventory.lock"
    };
    size_t n = sizeof(allowed) / sizeof(allowed[0]);
    for (size_t i = 0; i < n; ++i) {
        if (strcmp(filename, allowed[i]) == 0) return 1;
    }
    return 0;
}

int storage_resolve_data_path(const char *filename, char *out_path, size_t out_sz) {
    const char *dir = storage_get_data_dir();
    if (!filename || !*filename || !out_path || out_sz == 0 || !dir || !*dir) {
        return -1;
    }

    /* Block any path traversal, directory separators, or drive letters */
    for (const char *p = filename; *p; ++p) {
        unsigned char c = (unsigned char)*p;
        if (c == '/' || c == '\\' || c == ':' || c < 0x20) {
            return -1;
        }
    }
    if (strstr(filename, "..") != NULL) {
        return -1;
    }
    if (!is_allowed_filename(filename)) {
        return -1;
    }

    int written = snprintf(out_path, out_sz, "%s%c%s", dir, PATH_SEP, filename);
    if (written < 0 || (size_t)written >= out_sz) {
        return -1;
    }
    return 0;
}

int storage_lock(void) {
    if (g_lock_depth > 0) {
        g_lock_depth++;
        return 0;
    }

    char lock_path[MAX_PATH_LEN];
    if (storage_resolve_data_path(".inventory.lock", lock_path, sizeof(lock_path)) != 0) {
        return -1;
    }

#ifdef _WIN32
    HANDLE h = CreateFileA(
        lock_path,
        GENERIC_READ | GENERIC_WRITE,
        FILE_SHARE_READ | FILE_SHARE_WRITE,
        NULL,
        OPEN_ALWAYS,
        FILE_ATTRIBUTE_NORMAL,
        NULL
    );
    if (h == INVALID_HANDLE_VALUE) return -1;

    OVERLAPPED ov;
    memset(&ov, 0, sizeof(ov));
    if (!LockFileEx(h, LOCKFILE_EXCLUSIVE_LOCK, 0, 1, 0, &ov)) {
        CloseHandle(h);
        return -1;
    }
    g_lock_handle = h;
#else
    int fd = open(lock_path, O_CREAT | O_RDWR, 0600);
    if (fd < 0) return -1;
    while (flock(fd, LOCK_EX) != 0) {
        if (errno != EINTR) {
            close(fd);
            return -1;
        }
    }
    g_lock_fd = fd;
#endif
    g_lock_depth = 1;
    return 0;
}

void storage_unlock(void) {
    if (g_lock_depth <= 0) return;
    g_lock_depth--;
    if (g_lock_depth > 0) return;

#ifdef _WIN32
    if (g_lock_handle != INVALID_HANDLE_VALUE) {
        OVERLAPPED ov;
        memset(&ov, 0, sizeof(ov));
        UnlockFileEx(g_lock_handle, 0, 1, 0, &ov);
        CloseHandle(g_lock_handle);
        g_lock_handle = INVALID_HANDLE_VALUE;
    }
#else
    if (g_lock_fd >= 0) {
        flock(g_lock_fd, LOCK_UN);
        close(g_lock_fd);
        g_lock_fd = -1;
    }
#endif
}

static int build_temp_path(const char *target_path, char *tmp_path, size_t tmp_sz) {
#ifdef _WIN32
    unsigned long pid = (unsigned long)_getpid();
#else
    unsigned long pid = (unsigned long)getpid();
#endif
    int n = snprintf(tmp_path, tmp_sz, "%s.tmp.%lu", target_path, pid);
    if (n < 0 || (size_t)n >= tmp_sz) return -1;
    return 0;
}

static int atomic_replace_file(const char *tmp_path, const char *target_path) {
#ifdef _WIN32
    if (MoveFileExA(tmp_path, target_path, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        return 0;
    }
    remove(target_path);
    if (rename(tmp_path, target_path) == 0) {
        return 0;
    }
    return -1;
#else
    if (rename(tmp_path, target_path) == 0) {
        return 0;
    }
    return -1;
#endif
}

static int read_records_generic(const char *filename, size_t record_size,
                                void **out_items, size_t *out_count) {
    char path[MAX_PATH_LEN];
    *out_items = NULL;
    *out_count = 0;

    if (storage_resolve_data_path(filename, path, sizeof(path)) != 0) {
        return -1;
    }
    if (!file_exists(path)) {
        return 0;
    }

    FILE *fp = fopen(path, "rb");
    if (!fp) {
        return -1;
    }

    FileHeader hdr;
    size_t hdr_read = fread(&hdr, sizeof(hdr), 1, fp);
    if (hdr_read == 0) {
        fclose(fp);
        return 0;
    }
    if (hdr_read != 1 || hdr.magic != DATA_MAGIC || hdr.version != DATA_VERSION ||
        hdr.record_size != (uint32_t)record_size) {
        fclose(fp);
        return -1;
    }

    if (hdr.count == 0) {
        fclose(fp);
        return 0;
    }

    if (hdr.count > 1000000U) {
        fclose(fp);
        return -1;
    }

    void *buf = calloc(hdr.count, record_size);
    if (!buf) {
        fclose(fp);
        return -1;
    }

    if (fread(buf, record_size, hdr.count, fp) != hdr.count) {
        free(buf);
        fclose(fp);
        return -1;
    }

    fclose(fp);
    *out_items = buf;
    *out_count = hdr.count;
    return 0;
}

static int write_records_generic(const char *filename, size_t record_size,
                                 const void *items, size_t count) {
    char path[MAX_PATH_LEN];
    char tmp_path[MAX_PATH_LEN + 32];

    if (storage_resolve_data_path(filename, path, sizeof(path)) != 0) {
        return -1;
    }
    if (build_temp_path(path, tmp_path, sizeof(tmp_path)) != 0) {
        return -1;
    }

    if (storage_lock() != 0) {
        return -1;
    }

    FILE *fp = fopen(tmp_path, "wb");
    if (!fp) {
        storage_unlock();
        return -1;
    }

    FileHeader hdr;
    hdr.magic = DATA_MAGIC;
    hdr.version = DATA_VERSION;
    hdr.count = (uint32_t)count;
    hdr.record_size = (uint32_t)record_size;

    int ok = 1;
    if (fwrite(&hdr, sizeof(hdr), 1, fp) != 1) {
        ok = 0;
    }
    if (ok && count > 0 && fwrite(items, record_size, count, fp) != count) {
        ok = 0;
    }
    if (fflush(fp) != 0) {
        ok = 0;
    }
    if (fclose(fp) != 0) {
        ok = 0;
    }

    if (!ok || atomic_replace_file(tmp_path, path) != 0) {
        remove(tmp_path);
        storage_unlock();
        return -1;
    }

    storage_unlock();
    return 0;
}

int storage_read_products(Product **out_items, size_t *out_count) {
    return read_records_generic("products.dat", sizeof(Product),
                                (void **)out_items, out_count);
}

int storage_write_products(const Product *items, size_t count) {
    return write_records_generic("products.dat", sizeof(Product), items, count);
}

int storage_read_sales(Sale **out_items, size_t *out_count) {
    return read_records_generic("sales.dat", sizeof(Sale),
                                (void **)out_items, out_count);
}

int storage_write_sales(const Sale *items, size_t count) {
    return write_records_generic("sales.dat", sizeof(Sale), items, count);
}

int storage_read_stock_logs(StockLog **out_items, size_t *out_count) {
    return read_records_generic("stock_log.dat", sizeof(StockLog),
                                (void **)out_items, out_count);
}

static int write_stock_logs_internal(const StockLog *items, size_t count) {
    return write_records_generic("stock_log.dat", sizeof(StockLog), items, count);
}

int storage_append_stock_log(const StockLog *entry) {
    if (!entry) return -1;
    if (storage_lock() != 0) return -1;

    StockLog *logs = NULL;
    size_t count = 0;
    if (storage_read_stock_logs(&logs, &count) != 0) {
        storage_unlock();
        return -1;
    }

    int next_id = 1;
    for (size_t i = 0; i < count; ++i) {
        if (logs[i].log_id >= next_id) {
            next_id = logs[i].log_id + 1;
        }
    }

    StockLog *grown = realloc(logs, (count + 1) * sizeof(StockLog));
    if (!grown) {
        free(logs);
        storage_unlock();
        return -1;
    }
    logs = grown;
    logs[count] = *entry;
    logs[count].log_id = next_id;
    count++;

    int rc = write_stock_logs_internal(logs, count);
    free(logs);
    storage_unlock();
    return rc;
}

int storage_read_settings(AppSettings *out_settings) {
    if (!out_settings) return -1;
    AppSettings *arr = NULL;
    size_t count = 0;
    if (read_records_generic("settings.dat", sizeof(AppSettings),
                             (void **)&arr, &count) != 0) {
        return -1;
    }
    if (count == 0 || !arr) {
        memset(out_settings, 0, sizeof(*out_settings));
        out_settings->min_stock_level = 10;
        out_settings->tax_rate = 5.0;
        snprintf(out_settings->company_name, sizeof(out_settings->company_name),
                 "%s", "Smart Inventory Management System");
        snprintf(out_settings->currency, sizeof(out_settings->currency), "%s", "$");
        out_settings->updated_at = (long long)time(NULL);
        free(arr);
        return 0;
    }
    *out_settings = arr[0];
    free(arr);
    return 0;
}

int storage_write_settings(const AppSettings *settings) {
    if (!settings) return -1;
    return write_records_generic("settings.dat", sizeof(AppSettings), settings, 1);
}

int storage_read_users(UserAccount **out_users, size_t *out_count) {
    return read_records_generic("users.dat", sizeof(UserAccount),
                                (void **)out_users, out_count);
}

int storage_write_users(const UserAccount *users, size_t count) {
    return write_records_generic("users.dat", sizeof(UserAccount), users, count);
}

int storage_read_sessions(UserSession **out_sessions, size_t *out_count) {
    return read_records_generic("sessions.dat", sizeof(UserSession),
                                (void **)out_sessions, out_count);
}

int storage_write_sessions(const UserSession *sessions, size_t count) {
    return write_records_generic("sessions.dat", sizeof(UserSession), sessions, count);
}

void storage_localtime(long long epoch, struct tm *out_tm) {
    if (!out_tm) return;
    time_t t = (time_t)epoch;
#ifdef _WIN32
    #if defined(_MSC_VER)
        localtime_s(out_tm, &t);
    #else
        struct tm *tmp = localtime(&t);
        if (tmp) *out_tm = *tmp;
        else memset(out_tm, 0, sizeof(*out_tm));
    #endif
#else
    localtime_r(&t, out_tm);
#endif
}

void storage_format_timestamp(long long epoch, char *ts_buf, size_t ts_sz,
                              char *date_buf, size_t date_sz,
                              char *month_buf, size_t month_sz) {
    struct tm tm_info;
    storage_localtime(epoch, &tm_info);
    if (ts_buf && ts_sz > 0) {
        strftime(ts_buf, ts_sz, "%Y-%m-%d %H:%M:%S", &tm_info);
    }
    if (date_buf && date_sz > 0) {
        strftime(date_buf, date_sz, "%Y-%m-%d", &tm_info);
    }
    if (month_buf && month_sz > 0) {
        strftime(month_buf, month_sz, "%Y-%m", &tm_info);
    }
}
