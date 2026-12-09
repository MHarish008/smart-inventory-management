#ifndef STORAGE_H
#define STORAGE_H

#include <stddef.h>
#include <stdint.h>
#include <time.h>

#define MAX_ID_LEN       32
#define MAX_NAME_LEN     100
#define MAX_CATEGORY_LEN 64
#define MAX_SUPPLIER_LEN 100
#define MAX_NOTE_LEN     160
#define MAX_USER_LEN     64
#define MAX_PATH_LEN     512

#define DATA_MAGIC       0x53494D53U /* "SIMS" */
#define DATA_VERSION     1U

typedef struct {
    char id[MAX_ID_LEN];
    char name[MAX_NAME_LEN];
    char category[MAX_CATEGORY_LEN];
    int quantity;
    double price;
    char supplier[MAX_SUPPLIER_LEN];
    long long created_at;
    long long updated_at;
} Product;

typedef struct {
    int sale_id;
    char invoice_no[32];
    char product_id[MAX_ID_LEN];
    char product_name[MAX_NAME_LEN];
    char category[MAX_CATEGORY_LEN];
    int quantity;
    double unit_price;
    double subtotal;
    double tax_rate;
    double tax_amount;
    double total_price;
    char customer_name[MAX_NAME_LEN];
    char sold_by[MAX_USER_LEN];
    char date_str[16];      /* YYYY-MM-DD */
    char month_str[8];      /* YYYY-MM */
    char timestamp[24];     /* YYYY-MM-DD HH:MM:SS */
    long long sold_at;
} Sale;

typedef struct {
    int log_id;
    char product_id[MAX_ID_LEN];
    char product_name[MAX_NAME_LEN];
    char action[16];        /* CREATE, ADD, REDUCE, SALE, UPDATE, DELETE */
    int delta;
    int qty_before;
    int qty_after;
    char note[MAX_NOTE_LEN];
    char actor[MAX_USER_LEN];
    char timestamp[24];
    long long created_at;
} StockLog;

typedef struct {
    int min_stock_level;
    double tax_rate;
    char company_name[MAX_NAME_LEN];
    char currency[8];
    long long updated_at;
} AppSettings;

typedef struct {
    char username[MAX_USER_LEN];
    char full_name[MAX_NAME_LEN];
    char role[16];
    char password_hash[160];
    long long created_at;
} UserAccount;

typedef struct {
    char token[65];
    char csrf_token[65];
    char username[MAX_USER_LEN];
    char role[16];
    long long expires_at;
    long long created_at;
} UserSession;

/* Initialize storage directory; returns 0 on success, -1 on failure. */
int storage_init(const char *argv0);

/* Get resolved application data directory. */
const char *storage_get_data_dir(void);

/* Safely resolve an allowlisted filename inside DATA_DIR. Returns 0 on success, -1 if unsafe. */
int storage_resolve_data_path(const char *filename, char *out_path, size_t out_sz);

/* Exclusive cross-process file lock for atomic read-modify-write transactions. */
int storage_lock(void);
void storage_unlock(void);

/* Product persistence */
int storage_read_products(Product **out_items, size_t *out_count);
int storage_write_products(const Product *items, size_t count);

/* Sales persistence */
int storage_read_sales(Sale **out_items, size_t *out_count);
int storage_write_sales(const Sale *items, size_t count);

/* Stock movement log persistence */
int storage_read_stock_logs(StockLog **out_items, size_t *out_count);
int storage_append_stock_log(const StockLog *entry);

/* Settings persistence */
int storage_read_settings(AppSettings *out_settings);
int storage_write_settings(const AppSettings *settings);

/* User & session persistence */
int storage_read_users(UserAccount **out_users, size_t *out_count);
int storage_write_users(const UserAccount *users, size_t count);
int storage_read_sessions(UserSession **out_sessions, size_t *out_count);
int storage_write_sessions(const UserSession *sessions, size_t count);

/* Time formatting helpers */
void storage_localtime(long long epoch, struct tm *out_tm);
void storage_format_timestamp(long long epoch, char *ts_buf, size_t ts_sz,
                              char *date_buf, size_t date_sz,
                              char *month_buf, size_t month_sz);

#endif /* STORAGE_H */
