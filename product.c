#define _CRT_SECURE_NO_WARNINGS
#include "product.h"
#include "cgi_utils.h"

#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static int contains_ci(const char *haystack, const char *needle) {
    if (!haystack || !needle) return 0;
    if (!*needle) return 1;
    size_t nlen = strlen(needle);
    for (const char *p = haystack; *p; ++p) {
        size_t i = 0;
        while (i < nlen && p[i] &&
               tolower((unsigned char)p[i]) == tolower((unsigned char)needle[i])) {
            i++;
        }
        if (i == nlen) return 1;
    }
    return 0;
}

static int validate_product_fields(const Product *in, Product *clean,
                                   char *err_buf, size_t err_sz) {
    if (!in || !clean) return -1;
    memset(clean, 0, sizeof(*clean));

    if (cgi_validate_id(in->id, clean->id, sizeof(clean->id)) != 0) {
        if (err_buf) snprintf(err_buf, err_sz,
            "Invalid Product ID (use 1-31 letters, numbers, '-' or '_')");
        return -1;
    }
    if (cgi_validate_text(in->name, clean->name, sizeof(clean->name), 1) != 0) {
        if (err_buf) snprintf(err_buf, err_sz, "Valid Product Name is required");
        return -1;
    }
    if (cgi_validate_text(in->category, clean->category, sizeof(clean->category), 1) != 0) {
        if (err_buf) snprintf(err_buf, err_sz, "Valid Category is required");
        return -1;
    }
    if (cgi_validate_text(in->supplier, clean->supplier, sizeof(clean->supplier), 1) != 0) {
        if (err_buf) snprintf(err_buf, err_sz, "Valid Supplier Name is required");
        return -1;
    }
    if (in->quantity < 0 || in->quantity > 10000000) {
        if (err_buf) snprintf(err_buf, err_sz, "Quantity must be between 0 and 10,000,000");
        return -1;
    }
    if (!isfinite(in->price) || in->price <= 0.0 || in->price > 100000000.0) {
        if (err_buf) snprintf(err_buf, err_sz, "Price must be greater than 0");
        return -1;
    }
    clean->quantity = in->quantity;
    clean->price = in->price;
    return 0;
}

int addProduct(const Product *input, const char *actor, char *err_buf, size_t err_sz) {
    Product item;
    if (validate_product_fields(input, &item, err_buf, err_sz) != 0) {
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

    for (size_t i = 0; i < count; ++i) {
        if (cgi_strcasecmp(products[i].id, item.id) == 0) {
            free(products);
            storage_unlock();
            if (err_buf) snprintf(err_buf, err_sz,
                "Duplicate Product ID '%s' already exists", item.id);
            return -1;
        }
    }

    long long now = (long long)time(NULL);
    item.created_at = now;
    item.updated_at = now;

    Product *grown = realloc(products, (count + 1) * sizeof(Product));
    if (!grown) {
        free(products);
        storage_unlock();
        if (err_buf) snprintf(err_buf, err_sz, "Out of memory");
        return -1;
    }
    products = grown;
    products[count++] = item;

    if (storage_write_products(products, count) != 0) {
        free(products);
        storage_unlock();
        if (err_buf) snprintf(err_buf, err_sz, "Failed to save product to disk");
        return -1;
    }
    free(products);

    StockLog log;
    memset(&log, 0, sizeof(log));
    snprintf(log.product_id, sizeof(log.product_id), "%s", item.id);
    snprintf(log.product_name, sizeof(log.product_name), "%s", item.name);
    snprintf(log.action, sizeof(log.action), "%s", "CREATE");
    log.delta = item.quantity;
    log.qty_before = 0;
    log.qty_after = item.quantity;
    snprintf(log.note, sizeof(log.note), "%s", "Initial product added");
    snprintf(log.actor, sizeof(log.actor), "%s", actor ? actor : "system");
    log.created_at = now;
    storage_format_timestamp(now, log.timestamp, sizeof(log.timestamp), NULL, 0, NULL, 0);
    storage_append_stock_log(&log);

    storage_unlock();
    return 0;
}

int viewProducts(Product **out_products, size_t *out_count,
                 const char *category_filter, char *err_buf, size_t err_sz) {
    if (!out_products || !out_count) return -1;
    *out_products = NULL;
    *out_count = 0;

    Product *all = NULL;
    size_t total = 0;
    if (storage_read_products(&all, &total) != 0) {
        if (err_buf) snprintf(err_buf, err_sz, "Failed to read product database");
        return -1;
    }

    if (!category_filter || !*category_filter ||
        cgi_strcasecmp(category_filter, "ALL") == 0) {
        *out_products = all;
        *out_count = total;
        return 0;
    }

    Product *filtered = total > 0 ? calloc(total, sizeof(Product)) : NULL;
    size_t matched = 0;
    for (size_t i = 0; i < total; ++i) {
        if (cgi_strcasecmp(all[i].category, category_filter) == 0) {
            if (filtered) filtered[matched++] = all[i];
        }
    }
    free(all);
    *out_products = filtered;
    *out_count = matched;
    return 0;
}

int searchProduct(const char *query, Product **out_products, size_t *out_count,
                  char *err_buf, size_t err_sz) {
    if (!out_products || !out_count) return -1;
    *out_products = NULL;
    *out_count = 0;

    char qbuf[MAX_NAME_LEN];
    snprintf(qbuf, sizeof(qbuf), "%s", query ? query : "");
    cgi_trim(qbuf);

    Product *all = NULL;
    size_t total = 0;
    if (storage_read_products(&all, &total) != 0) {
        if (err_buf) snprintf(err_buf, err_sz, "Failed to read product database");
        return -1;
    }

    if (qbuf[0] == '\0') {
        *out_products = all;
        *out_count = total;
        return 0;
    }

    Product *matches = total > 0 ? calloc(total, sizeof(Product)) : NULL;
    size_t matched = 0;
    for (size_t i = 0; i < total; ++i) {
        if (contains_ci(all[i].id, qbuf) ||
            contains_ci(all[i].name, qbuf) ||
            contains_ci(all[i].category, qbuf) ||
            contains_ci(all[i].supplier, qbuf)) {
            if (matches) matches[matched++] = all[i];
        }
    }
    free(all);
    *out_products = matches;
    *out_count = matched;
    return 0;
}

int updateProduct(const Product *updated, const char *actor, char *err_buf, size_t err_sz) {
    Product clean;
    if (validate_product_fields(updated, &clean, err_buf, err_sz) != 0) {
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
        if (cgi_strcasecmp(products[i].id, clean.id) == 0) {
            idx = (int)i;
            break;
        }
    }

    if (idx < 0) {
        free(products);
        storage_unlock();
        if (err_buf) snprintf(err_buf, err_sz, "Product ID '%s' not found", clean.id);
        return -1;
    }

    long long now = (long long)time(NULL);
    int old_qty = products[idx].quantity;
    clean.created_at = products[idx].created_at;
    clean.updated_at = now;
    snprintf(clean.id, sizeof(clean.id), "%s", products[idx].id);
    products[idx] = clean;

    if (storage_write_products(products, count) != 0) {
        free(products);
        storage_unlock();
        if (err_buf) snprintf(err_buf, err_sz, "Failed to save updated product");
        return -1;
    }
    free(products);

    if (old_qty != clean.quantity) {
        StockLog log;
        memset(&log, 0, sizeof(log));
        snprintf(log.product_id, sizeof(log.product_id), "%s", clean.id);
        snprintf(log.product_name, sizeof(log.product_name), "%s", clean.name);
        snprintf(log.action, sizeof(log.action), "%s", "UPDATE");
        log.delta = clean.quantity - old_qty;
        log.qty_before = old_qty;
        log.qty_after = clean.quantity;
        snprintf(log.note, sizeof(log.note), "%s", "Quantity adjusted during product edit");
        snprintf(log.actor, sizeof(log.actor), "%s", actor ? actor : "system");
        log.created_at = now;
        storage_format_timestamp(now, log.timestamp, sizeof(log.timestamp), NULL, 0, NULL, 0);
        storage_append_stock_log(&log);
    }

    storage_unlock();
    return 0;
}

int deleteProduct(const char *id, const char *actor, char *err_buf, size_t err_sz) {
    char clean_id[MAX_ID_LEN];
    if (cgi_validate_id(id, clean_id, sizeof(clean_id)) != 0) {
        if (err_buf) snprintf(err_buf, err_sz, "Invalid Product ID");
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

    Product removed = products[idx];
    for (size_t i = (size_t)idx; i + 1 < count; ++i) {
        products[i] = products[i + 1];
    }
    count--;

    if (storage_write_products(products, count) != 0) {
        free(products);
        storage_unlock();
        if (err_buf) snprintf(err_buf, err_sz, "Failed to delete product");
        return -1;
    }
    free(products);

    long long now = (long long)time(NULL);
    StockLog log;
    memset(&log, 0, sizeof(log));
    snprintf(log.product_id, sizeof(log.product_id), "%s", removed.id);
    snprintf(log.product_name, sizeof(log.product_name), "%s", removed.name);
    snprintf(log.action, sizeof(log.action), "%s", "DELETE");
    log.delta = -removed.quantity;
    log.qty_before = removed.quantity;
    log.qty_after = 0;
    snprintf(log.note, sizeof(log.note), "%s", "Product deleted from catalog");
    snprintf(log.actor, sizeof(log.actor), "%s", actor ? actor : "system");
    log.created_at = now;
    storage_format_timestamp(now, log.timestamp, sizeof(log.timestamp), NULL, 0, NULL, 0);
    storage_append_stock_log(&log);

    storage_unlock();
    return 0;
}

void product_print_json(FILE *out, const Product *p, int min_stock_level) {
    const char *status = "IN_STOCK";
    if (p->quantity <= 0) status = "OUT_OF_STOCK";
    else if (p->quantity <= min_stock_level) status = "LOW_STOCK";

    fputs("{\"id\":", out);
    cgi_json_print_str(out, p->id);
    fputs(",\"name\":", out);
    cgi_json_print_str(out, p->name);
    fputs(",\"category\":", out);
    cgi_json_print_str(out, p->category);
    fprintf(out, ",\"quantity\":%d,\"price\":%.2f,\"stock_value\":%.2f,\"supplier\":",
            p->quantity, p->price, p->price * p->quantity);
    cgi_json_print_str(out, p->supplier);
    fputs(",\"status\":", out);
    cgi_json_print_str(out, status);
    fprintf(out, ",\"created_at\":%lld,\"updated_at\":%lld}", p->created_at, p->updated_at);
}

void product_print_json_array(FILE *out, const Product *items, size_t count, int min_stock_level) {
    fputc('[', out);
    for (size_t i = 0; i < count; ++i) {
        if (i > 0) fputc(',', out);
        product_print_json(out, &items[i], min_stock_level);
    }
    fputc(']', out);
}
