#define _CRT_SECURE_NO_WARNINGS
#include "stock.h"
#include "cgi_utils.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static int adjust_stock_internal(const char *product_id, int delta,
                                 const char *action_name, const char *note,
                                 const char *actor, Product *out_updated,
                                 char *err_buf, size_t err_sz) {
    char clean_id[MAX_ID_LEN];
    char clean_note[MAX_NOTE_LEN];

    if (cgi_validate_id(product_id, clean_id, sizeof(clean_id)) != 0) {
        if (err_buf) snprintf(err_buf, err_sz, "Invalid Product ID");
        return -1;
    }
    if (cgi_validate_text(note, clean_note, sizeof(clean_note), 0) != 0) {
        if (err_buf) snprintf(err_buf, err_sz, "Invalid stock note");
        return -1;
    }

    if (storage_lock() != 0) {
        if (err_buf) snprintf(err_buf, err_sz, "Failed to acquire inventory lock");
        return -1;
    }

    Product *products = NULL;
    size_t count = 0;
    if (storage_read_products(&products, &count) != 0) {
        storage_unlock();
        if (err_buf) snprintf(err_buf, err_sz, "Failed to read product database");
        return -1;
    }

    int idx = -1;
    for (size_t i = 0; i < count; ++i) {
        if (cgi_strcasecmp(products[i].id, clean_id) == 0) {
            idx = (int)i;
            break;
        }
    }

    if (idx < 0) {
        free(products);
        storage_unlock();
        if (err_buf) snprintf(err_buf, err_sz, "Product ID '%s' not found", clean_id);
        return -1;
    }

    int before = products[idx].quantity;
    long long after_ll = (long long)before + (long long)delta;
    if (after_ll < 0) {
        free(products);
        storage_unlock();
        if (err_buf) {
            snprintf(err_buf, err_sz,
                     "Insufficient stock: available %d, cannot reduce by %d",
                     before, -delta);
        }
        return -1;
    }
    if (after_ll > 10000000LL) {
        free(products);
        storage_unlock();
        if (err_buf) snprintf(err_buf, err_sz, "Resulting stock exceeds maximum limit");
        return -1;
    }

    long long now = (long long)time(NULL);
    products[idx].quantity = (int)after_ll;
    products[idx].updated_at = now;
    Product updated_copy = products[idx];

    if (storage_write_products(products, count) != 0) {
        free(products);
        storage_unlock();
        if (err_buf) snprintf(err_buf, err_sz, "Failed to update inventory database");
        return -1;
    }
    free(products);

    StockLog log;
    memset(&log, 0, sizeof(log));
    snprintf(log.product_id, sizeof(log.product_id), "%s", updated_copy.id);
    snprintf(log.product_name, sizeof(log.product_name), "%s", updated_copy.name);
    snprintf(log.action, sizeof(log.action), "%s", action_name);
    log.delta = delta;
    log.qty_before = before;
    log.qty_after = updated_copy.quantity;
    snprintf(log.note, sizeof(log.note), "%s",
             clean_note[0] ? clean_note : (delta > 0 ? "Stock replenished" : "Stock reduced"));
    snprintf(log.actor, sizeof(log.actor), "%s", actor ? actor : "system");
    log.created_at = now;
    storage_format_timestamp(now, log.timestamp, sizeof(log.timestamp), NULL, 0, NULL, 0);
    storage_append_stock_log(&log);

    storage_unlock();
    if (out_updated) *out_updated = updated_copy;
    return 0;
}

int addStock(const char *product_id, int amount, const char *note,
             const char *actor, Product *out_updated, char *err_buf, size_t err_sz) {
    if (amount <= 0 || amount > 1000000) {
        if (err_buf) snprintf(err_buf, err_sz, "Stock addition amount must be between 1 and 1,000,000");
        return -1;
    }
    return adjust_stock_internal(product_id, amount, "ADD", note, actor,
                                 out_updated, err_buf, err_sz);
}

int reduceStock(const char *product_id, int amount, const char *note,
                const char *actor, Product *out_updated, char *err_buf, size_t err_sz) {
    if (amount <= 0 || amount > 1000000) {
        if (err_buf) snprintf(err_buf, err_sz, "Stock reduction amount must be between 1 and 1,000,000");
        return -1;
    }
    return adjust_stock_internal(product_id, -amount, "REDUCE", note, actor,
                                 out_updated, err_buf, err_sz);
}

static int compare_low_stock(const void *a, const void *b) {
    const Product *pa = (const Product *)a;
    const Product *pb = (const Product *)b;
    if (pa->quantity != pb->quantity) return pa->quantity - pb->quantity;
    return cgi_strcasecmp(pa->name, pb->name);
}

int getLowStockProducts(int min_stock_override, Product **out_products,
                        size_t *out_count, int *out_threshold,
                        char *err_buf, size_t err_sz) {
    if (!out_products || !out_count) return -1;
    *out_products = NULL;
    *out_count = 0;

    int threshold = min_stock_override;
    if (threshold < 0) {
        AppSettings settings;
        if (storage_read_settings(&settings) != 0) {
            if (err_buf) snprintf(err_buf, err_sz, "Failed to read settings");
            return -1;
        }
        threshold = settings.min_stock_level;
    }
    if (out_threshold) *out_threshold = threshold;

    Product *all = NULL;
    size_t total = 0;
    if (storage_read_products(&all, &total) != 0) {
        if (err_buf) snprintf(err_buf, err_sz, "Failed to read product database");
        return -1;
    }

    Product *low = total > 0 ? calloc(total, sizeof(Product)) : NULL;
    size_t low_count = 0;
    for (size_t i = 0; i < total; ++i) {
        if (all[i].quantity <= threshold) {
            if (low) low[low_count++] = all[i];
        }
    }
    free(all);

    if (low_count > 1) {
        qsort(low, low_count, sizeof(Product), compare_low_stock);
    }

    *out_products = low;
    *out_count = low_count;
    return 0;
}

void stock_print_logs_json(FILE *out, const StockLog *logs, size_t count, size_t limit) {
    fputc('[', out);
    size_t printed = 0;
    for (size_t i = count; i > 0; --i) {
        if (limit > 0 && printed >= limit) break;
        const StockLog *l = &logs[i - 1];
        if (printed > 0) fputc(',', out);

        fprintf(out, "{\"log_id\":%d,\"product_id\":", l->log_id);
        cgi_json_print_str(out, l->product_id);
        fputs(",\"product_name\":", out);
        cgi_json_print_str(out, l->product_name);
        fputs(",\"action\":", out);
        cgi_json_print_str(out, l->action);
        fprintf(out, ",\"delta\":%d,\"qty_before\":%d,\"qty_after\":%d,\"note\":",
                l->delta, l->qty_before, l->qty_after);
        cgi_json_print_str(out, l->note);
        fputs(",\"actor\":", out);
        cgi_json_print_str(out, l->actor);
        fputs(",\"timestamp\":", out);
        cgi_json_print_str(out, l->timestamp);
        fputc('}', out);
        printed++;
    }
    fputc(']', out);
}
