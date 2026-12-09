#define _CRT_SECURE_NO_WARNINGS
#include "reports.h"
#include "cgi_utils.h"
#include "product.h"
#include "sales.h"
#include "stock.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    char key[64];
    int count;
    int quantity;
    double revenue;
} BucketAgg;

typedef struct {
    char product_id[MAX_ID_LEN];
    char product_name[MAX_NAME_LEN];
    char category[MAX_CATEGORY_LEN];
    int units_sold;
    int transactions;
    double revenue;
    int current_stock;
} ProductSalesAgg;

static int cmp_bucket_key_asc(const void *a, const void *b) {
    const BucketAgg *ba = (const BucketAgg *)a;
    const BucketAgg *bb = (const BucketAgg *)b;
    return strcmp(ba->key, bb->key);
}

static int cmp_product_sales_desc(const void *a, const void *b) {
    const ProductSalesAgg *pa = (const ProductSalesAgg *)a;
    const ProductSalesAgg *pb = (const ProductSalesAgg *)b;
    if (pb->units_sold != pa->units_sold) return pb->units_sold - pa->units_sold;
    if (pb->revenue > pa->revenue) return 1;
    if (pb->revenue < pa->revenue) return -1;
    return cgi_strcasecmp(pa->product_name, pb->product_name);
}

static BucketAgg *aggregate_sales_by_key(const Sale *sales, size_t scount,
                                         int by_month, size_t *out_n) {
    *out_n = 0;
    if (scount == 0) return NULL;

    BucketAgg *buckets = calloc(scount, sizeof(BucketAgg));
    if (!buckets) return NULL;
    size_t n = 0;

    for (size_t i = 0; i < scount; ++i) {
        const char *k = by_month ? sales[i].month_str : sales[i].date_str;
        int idx = -1;
        for (size_t j = 0; j < n; ++j) {
            if (strcmp(buckets[j].key, k) == 0) {
                idx = (int)j;
                break;
            }
        }
        if (idx < 0) {
            idx = (int)n++;
            snprintf(buckets[idx].key, sizeof(buckets[idx].key), "%s", k);
        }
        buckets[idx].count++;
        buckets[idx].quantity += sales[i].quantity;
        buckets[idx].revenue += sales[i].total_price;
    }

    if (n > 1) {
        qsort(buckets, n, sizeof(BucketAgg), cmp_bucket_key_asc);
    }
    *out_n = n;
    return buckets;
}

static BucketAgg *aggregate_stock_by_category(const Product *products, size_t pcount, size_t *out_n) {
    *out_n = 0;
    if (pcount == 0) return NULL;

    BucketAgg *cats = calloc(pcount, sizeof(BucketAgg));
    if (!cats) return NULL;
    size_t n = 0;

    for (size_t i = 0; i < pcount; ++i) {
        int idx = -1;
        for (size_t j = 0; j < n; ++j) {
            if (cgi_strcasecmp(cats[j].key, products[i].category) == 0) {
                idx = (int)j;
                break;
            }
        }
        if (idx < 0) {
            idx = (int)n++;
            snprintf(cats[idx].key, sizeof(cats[idx].key), "%s", products[i].category);
        }
        cats[idx].count++;
        cats[idx].quantity += products[i].quantity;
        cats[idx].revenue += products[i].price * (double)products[i].quantity;
    }

    *out_n = n;
    return cats;
}

static ProductSalesAgg *aggregate_product_sales(const Product *products, size_t pcount,
                                                const Sale *sales, size_t scount,
                                                size_t *out_n) {
    *out_n = 0;
    size_t cap = pcount + scount;
    if (cap == 0) return NULL;

    ProductSalesAgg *agg = calloc(cap, sizeof(ProductSalesAgg));
    if (!agg) return NULL;
    size_t n = 0;

    for (size_t i = 0; i < pcount; ++i) {
        snprintf(agg[n].product_id, sizeof(agg[n].product_id), "%s", products[i].id);
        snprintf(agg[n].product_name, sizeof(agg[n].product_name), "%s", products[i].name);
        snprintf(agg[n].category, sizeof(agg[n].category), "%s", products[i].category);
        agg[n].current_stock = products[i].quantity;
        n++;
    }

    for (size_t i = 0; i < scount; ++i) {
        int idx = -1;
        for (size_t j = 0; j < n; ++j) {
            if (cgi_strcasecmp(agg[j].product_id, sales[i].product_id) == 0) {
                idx = (int)j;
                break;
            }
        }
        if (idx < 0) {
            idx = (int)n++;
            snprintf(agg[idx].product_id, sizeof(agg[idx].product_id), "%s", sales[i].product_id);
            snprintf(agg[idx].product_name, sizeof(agg[idx].product_name), "%s", sales[i].product_name);
            snprintf(agg[idx].category, sizeof(agg[idx].category), "%s", sales[i].category);
            agg[idx].current_stock = 0;
        }
        agg[idx].units_sold += sales[i].quantity;
        agg[idx].transactions++;
        agg[idx].revenue += sales[i].total_price;
    }

    if (n > 1) {
        qsort(agg, n, sizeof(ProductSalesAgg), cmp_product_sales_desc);
    }
    *out_n = n;
    return agg;
}

static void print_bucket_array_json(FILE *out, const BucketAgg *arr, size_t n,
                                    const char *key_field_name) {
    fputc('[', out);
    for (size_t i = 0; i < n; ++i) {
        if (i > 0) fputc(',', out);
        fprintf(out, "{\"%s\":", key_field_name);
        cgi_json_print_str(out, arr[i].key);
        fprintf(out, ",\"count\":%d,\"quantity\":%d,\"revenue\":%.2f}",
                arr[i].count, arr[i].quantity, arr[i].revenue);
    }
    fputc(']', out);
}

static void print_product_sales_json(FILE *out, const ProductSalesAgg *arr, size_t n,
                                     size_t limit, int sold_only) {
    fputc('[', out);
    size_t printed = 0;
    for (size_t i = 0; i < n; ++i) {
        if (sold_only && arr[i].units_sold == 0) continue;
        if (limit > 0 && printed >= limit) break;
        if (printed > 0) fputc(',', out);
        fputs("{\"product_id\":", out);
        cgi_json_print_str(out, arr[i].product_id);
        fputs(",\"product_name\":", out);
        cgi_json_print_str(out, arr[i].product_name);
        fputs(",\"category\":", out);
        cgi_json_print_str(out, arr[i].category);
        fprintf(out, ",\"units_sold\":%d,\"transactions\":%d,\"revenue\":%.2f,\"current_stock\":%d}",
                arr[i].units_sold, arr[i].transactions, arr[i].revenue, arr[i].current_stock);
        printed++;
    }
    fputc(']', out);
}

static void compute_revenue_from_arrays(const Product *products, size_t pcount,
                                        const Sale *sales, size_t scount,
                                        int min_stock_level,
                                        RevenueSummary *out) {
    memset(out, 0, sizeof(*out));
    out->total_products = (int)pcount;
    for (size_t i = 0; i < pcount; ++i) {
        out->total_stock_quantity += products[i].quantity;
        out->inventory_valuation += products[i].price * (double)products[i].quantity;
        if (products[i].quantity <= 0) {
            out->out_of_stock_count++;
            out->low_stock_count++;
        } else if (products[i].quantity <= min_stock_level) {
            out->low_stock_count++;
        }
    }

    out->total_sales_count = (int)scount;
    for (size_t i = 0; i < scount; ++i) {
        out->total_units_sold += sales[i].quantity;
        out->subtotal_revenue += sales[i].subtotal;
        out->total_tax += sales[i].tax_amount;
        out->total_revenue += sales[i].total_price;
    }
    if (scount > 0) {
        out->avg_order_value = out->total_revenue / (double)scount;
    }
}

int calculateRevenue(RevenueSummary *out_summary, char *err_buf, size_t err_sz) {
    if (!out_summary) return -1;

    AppSettings settings;
    if (storage_read_settings(&settings) != 0) {
        if (err_buf) snprintf(err_buf, err_sz, "Failed to read settings");
        return -1;
    }

    Product *products = NULL;
    size_t pcount = 0;
    if (storage_read_products(&products, &pcount) != 0) {
        if (err_buf) snprintf(err_buf, err_sz, "Failed to read product database");
        return -1;
    }

    Sale *sales = NULL;
    size_t scount = 0;
    if (storage_read_sales(&sales, &scount) != 0) {
        free(products);
        if (err_buf) snprintf(err_buf, err_sz, "Failed to read sales database");
        return -1;
    }

    compute_revenue_from_arrays(products, pcount, sales, scount,
                                settings.min_stock_level, out_summary);
    free(products);
    free(sales);
    return 0;
}

int reports_print_dashboard_json(FILE *out, char *err_buf, size_t err_sz) {
    AppSettings settings;
    if (storage_read_settings(&settings) != 0) {
        if (err_buf) snprintf(err_buf, err_sz, "Failed to read settings");
        return -1;
    }

    Product *products = NULL;
    size_t pcount = 0;
    if (storage_read_products(&products, &pcount) != 0) {
        if (err_buf) snprintf(err_buf, err_sz, "Failed to read products");
        return -1;
    }

    Sale *sales = NULL;
    size_t scount = 0;
    if (storage_read_sales(&sales, &scount) != 0) {
        free(products);
        if (err_buf) snprintf(err_buf, err_sz, "Failed to read sales");
        return -1;
    }

    RevenueSummary rev;
    compute_revenue_from_arrays(products, pcount, sales, scount,
                                settings.min_stock_level, &rev);

    size_t monthly_n = 0;
    BucketAgg *monthly = aggregate_sales_by_key(sales, scount, 1, &monthly_n);

    size_t cat_n = 0;
    BucketAgg *cats = aggregate_stock_by_category(products, pcount, &cat_n);

    size_t psales_n = 0;
    ProductSalesAgg *psales = aggregate_product_sales(products, pcount, sales, scount, &psales_n);

    Product *low_products = NULL;
    size_t low_count = 0;
    int threshold = settings.min_stock_level;
    getLowStockProducts(threshold, &low_products, &low_count, NULL, NULL, 0);

    fputs("{\"success\":true,\"settings\":{\"min_stock_level\":", out);
    fprintf(out, "%d,\"tax_rate\":%.2f,\"company_name\":", settings.min_stock_level, settings.tax_rate);
    cgi_json_print_str(out, settings.company_name);
    fputs(",\"currency\":", out);
    cgi_json_print_str(out, settings.currency);

    fprintf(out, "},\"summary\":{\"total_products\":%d,\"total_stock_quantity\":%d,"
                 "\"total_sales\":%d,\"total_units_sold\":%d,\"low_stock_products\":%d,"
                 "\"out_of_stock_products\":%d,\"subtotal_revenue\":%.2f,"
                 "\"total_tax\":%.2f,\"total_revenue\":%.2f,\"avg_order_value\":%.2f,"
                 "\"inventory_valuation\":%.2f},",
            rev.total_products, rev.total_stock_quantity, rev.total_sales_count,
            rev.total_units_sold, rev.low_stock_count, rev.out_of_stock_count,
            rev.subtotal_revenue, rev.total_tax, rev.total_revenue,
            rev.avg_order_value, rev.inventory_valuation);

    fputs("\"monthly_sales\":", out);
    print_bucket_array_json(out, monthly, monthly_n, "month");

    fputs(",\"stock_overview\":", out);
    print_bucket_array_json(out, cats, cat_n, "category");

    fputs(",\"best_selling\":", out);
    print_product_sales_json(out, psales, psales_n, 6, 1);

    fputs(",\"recent_transactions\":", out);
    sales_print_json_array(out, sales, scount, 8);

    fputs(",\"low_stock_items\":", out);
    product_print_json_array(out, low_products, low_count, threshold);

    fputs("}\n", out);

    free(products);
    free(sales);
    free(monthly);
    free(cats);
    free(psales);
    free(low_products);
    return 0;
}

int generateSalesReport(FILE *out, const char *report_type,
                        const char *date_filter, const char *month_filter,
                        char *err_buf, size_t err_sz) {
    (void)report_type;

    if (date_filter && *date_filter && cgi_validate_date(date_filter) != 0) {
        if (err_buf) snprintf(err_buf, err_sz, "Invalid date format (expected YYYY-MM-DD)");
        return -1;
    }
    if (month_filter && *month_filter && cgi_validate_month(month_filter) != 0) {
        if (err_buf) snprintf(err_buf, err_sz, "Invalid month format (expected YYYY-MM)");
        return -1;
    }

    AppSettings settings;
    if (storage_read_settings(&settings) != 0) {
        if (err_buf) snprintf(err_buf, err_sz, "Failed to read settings");
        return -1;
    }

    Product *products = NULL;
    size_t pcount = 0;
    if (storage_read_products(&products, &pcount) != 0) {
        if (err_buf) snprintf(err_buf, err_sz, "Failed to read products");
        return -1;
    }

    Sale *sales = NULL;
    size_t scount = 0;
    if (storage_read_sales(&sales, &scount) != 0) {
        free(products);
        if (err_buf) snprintf(err_buf, err_sz, "Failed to read sales");
        return -1;
    }

    RevenueSummary rev;
    compute_revenue_from_arrays(products, pcount, sales, scount,
                                settings.min_stock_level, &rev);

    size_t daily_n = 0;
    BucketAgg *daily = aggregate_sales_by_key(sales, scount, 0, &daily_n);

    size_t monthly_n = 0;
    BucketAgg *monthly = aggregate_sales_by_key(sales, scount, 1, &monthly_n);

    size_t psales_n = 0;
    ProductSalesAgg *psales = aggregate_product_sales(products, pcount, sales, scount, &psales_n);

    Product *low_products = NULL;
    size_t low_count = 0;
    getLowStockProducts(settings.min_stock_level, &low_products, &low_count, NULL, NULL, 0);

    /* Filtered daily/monthly transaction lists */
    Sale *daily_tx = scount > 0 ? calloc(scount, sizeof(Sale)) : NULL;
    size_t daily_tx_n = 0;
    double daily_total = 0.0;
    int daily_units = 0;

    Sale *monthly_tx = scount > 0 ? calloc(scount, sizeof(Sale)) : NULL;
    size_t monthly_tx_n = 0;
    double monthly_total = 0.0;
    int monthly_units = 0;

    for (size_t i = 0; i < scount; ++i) {
        if (!date_filter || !*date_filter || strcmp(sales[i].date_str, date_filter) == 0) {
            if (daily_tx) daily_tx[daily_tx_n++] = sales[i];
            daily_total += sales[i].total_price;
            daily_units += sales[i].quantity;
        }
        if (!month_filter || !*month_filter || strcmp(sales[i].month_str, month_filter) == 0) {
            if (monthly_tx) monthly_tx[monthly_tx_n++] = sales[i];
            monthly_total += sales[i].total_price;
            monthly_units += sales[i].quantity;
        }
    }

    fprintf(out, "{\"success\":true,\"min_stock_level\":%d,\"currency\":",
            settings.min_stock_level);
    cgi_json_print_str(out, settings.currency);

    fprintf(out, ",\"revenue_report\":{\"total_products\":%d,\"total_stock_quantity\":%d,"
                 "\"total_transactions\":%d,\"total_units_sold\":%d,"
                 "\"subtotal_revenue\":%.2f,\"total_tax\":%.2f,\"total_revenue\":%.2f,"
                 "\"avg_order_value\":%.2f,\"inventory_valuation\":%.2f},",
            rev.total_products, rev.total_stock_quantity, rev.total_sales_count,
            rev.total_units_sold, rev.subtotal_revenue, rev.total_tax,
            rev.total_revenue, rev.avg_order_value, rev.inventory_valuation);

    fputs("\"daily_summary\":", out);
    print_bucket_array_json(out, daily, daily_n, "date");

    fprintf(out, ",\"daily_filtered\":{\"date\":");
    cgi_json_print_str(out, date_filter ? date_filter : "");
    fprintf(out, ",\"transactions_count\":%lu,\"units_sold\":%d,\"total_revenue\":%.2f,\"transactions\":",
            (unsigned long)daily_tx_n, daily_units, daily_total);
    sales_print_json_array(out, daily_tx, daily_tx_n, 0);
    fputc('}', out);

    fputs(",\"monthly_summary\":", out);
    print_bucket_array_json(out, monthly, monthly_n, "month");

    fprintf(out, ",\"monthly_filtered\":{\"month\":");
    cgi_json_print_str(out, month_filter ? month_filter : "");
    fprintf(out, ",\"transactions_count\":%lu,\"units_sold\":%d,\"total_revenue\":%.2f,\"transactions\":",
            (unsigned long)monthly_tx_n, monthly_units, monthly_total);
    sales_print_json_array(out, monthly_tx, monthly_tx_n, 0);
    fputc('}', out);

    fputs(",\"product_wise_sales\":", out);
    print_product_sales_json(out, psales, psales_n, 0, 0);

    fputs(",\"best_selling_products\":", out);
    print_product_sales_json(out, psales, psales_n, 10, 1);

    fputs(",\"low_stock_report\":", out);
    product_print_json_array(out, low_products, low_count, settings.min_stock_level);

    fputs("}\n", out);

    free(products);
    free(sales);
    free(daily);
    free(monthly);
    free(psales);
    free(low_products);
    free(daily_tx);
    free(monthly_tx);
    return 0;
}
