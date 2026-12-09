#define _CRT_SECURE_NO_WARNINGS
#include "sales.h"
#include "cgi_utils.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static double round_cents(double v) {
    return floor(v * 100.0 + 0.5) / 100.0;
}

int sellProduct(const char *product_id, int quantity, const char *customer_name,
                const char *actor, Sale *out_sale, char *err_buf, size_t err_sz) {
    char clean_id[MAX_ID_LEN];
    char clean_customer[MAX_NAME_LEN];

    if (cgi_validate_id(product_id, clean_id, sizeof(clean_id)) != 0) {
        if (err_buf) snprintf(err_buf, err_sz, "Invalid Product ID");
        return -1;
    }
    if (quantity <= 0 || quantity > 1000000) {
        if (err_buf) snprintf(err_buf, err_sz, "Sale quantity must be between 1 and 1,000,000");
        return -1;
    }
    if (cgi_validate_text(customer_name, clean_customer, sizeof(clean_customer), 0) != 0) {
        if (err_buf) snprintf(err_buf, err_sz, "Invalid customer name");
        return -1;
    }
    if (clean_customer[0] == '\0') {
        snprintf(clean_customer, sizeof(clean_customer), "%s", "Walk-in Customer");
    }

    if (storage_lock() != 0) {
        if (err_buf) snprintf(err_buf, err_sz, "Failed to acquire inventory lock");
        return -1;
    }

    Product *products = NULL;
    size_t pcount = 0;
    if (storage_read_products(&products, &pcount) != 0) {
        storage_unlock();
        if (err_buf) snprintf(err_buf, err_sz, "Failed to read product database");
        return -1;
    }

    int pidx = -1;
    for (size_t i = 0; i < pcount; ++i) {
        if (cgi_strcasecmp(products[i].id, clean_id) == 0) {
            pidx = (int)i;
            break;
        }
    }

    if (pidx < 0) {
        free(products);
        storage_unlock();
        if (err_buf) snprintf(err_buf, err_sz, "Product ID '%s' not found", clean_id);
        return -1;
    }

    if (products[pidx].quantity < quantity) {
        int avail = products[pidx].quantity;
        char pname[MAX_NAME_LEN];
        snprintf(pname, sizeof(pname), "%s", products[pidx].name);
        free(products);
        storage_unlock();
        if (err_buf) {
            snprintf(err_buf, err_sz,
                     "Insufficient stock for '%s': available %d, requested %d",
                     pname, avail, quantity);
        }
        return -1;
    }

    AppSettings settings;
    if (storage_read_settings(&settings) != 0) {
        free(products);
        storage_unlock();
        if (err_buf) snprintf(err_buf, err_sz, "Failed to read application settings");
        return -1;
    }

    Sale *sales = NULL;
    size_t scount = 0;
    if (storage_read_sales(&sales, &scount) != 0) {
        free(products);
        storage_unlock();
        if (err_buf) snprintf(err_buf, err_sz, "Failed to read sales database");
        return -1;
    }

    int next_sale_id = 1;
    for (size_t i = 0; i < scount; ++i) {
        if (sales[i].sale_id >= next_sale_id) {
            next_sale_id = sales[i].sale_id + 1;
        }
    }

    long long now = (long long)time(NULL);
    struct tm tm_now;
    storage_localtime(now, &tm_now);
    int year = tm_now.tm_year + 1900;

    Sale sale;
    memset(&sale, 0, sizeof(sale));
    sale.sale_id = next_sale_id;
    snprintf(sale.invoice_no, sizeof(sale.invoice_no), "INV-%04d-%04d", year, next_sale_id);
    snprintf(sale.product_id, sizeof(sale.product_id), "%s", products[pidx].id);
    snprintf(sale.product_name, sizeof(sale.product_name), "%s", products[pidx].name);
    snprintf(sale.category, sizeof(sale.category), "%s", products[pidx].category);
    sale.quantity = quantity;
    sale.unit_price = products[pidx].price;
    sale.subtotal = round_cents(sale.unit_price * (double)quantity);
    sale.tax_rate = settings.tax_rate;
    sale.tax_amount = round_cents(sale.subtotal * (settings.tax_rate / 100.0));
    sale.total_price = round_cents(sale.subtotal + sale.tax_amount);
    snprintf(sale.customer_name, sizeof(sale.customer_name), "%s", clean_customer);
    snprintf(sale.sold_by, sizeof(sale.sold_by), "%s", actor ? actor : "admin");
    sale.sold_at = now;
    storage_format_timestamp(now, sale.timestamp, sizeof(sale.timestamp),
                             sale.date_str, sizeof(sale.date_str),
                             sale.month_str, sizeof(sale.month_str));

    int qty_before = products[pidx].quantity;
    products[pidx].quantity -= quantity;
    products[pidx].updated_at = now;
    int qty_after = products[pidx].quantity;

    Sale *grown_sales = realloc(sales, (scount + 1) * sizeof(Sale));
    if (!grown_sales) {
        free(products);
        free(sales);
        storage_unlock();
        if (err_buf) snprintf(err_buf, err_sz, "Out of memory");
        return -1;
    }
    sales = grown_sales;
    sales[scount++] = sale;

    if (storage_write_products(products, pcount) != 0) {
        free(products);
        free(sales);
        storage_unlock();
        if (err_buf) snprintf(err_buf, err_sz, "Failed to update product stock");
        return -1;
    }
    free(products);

    if (storage_write_sales(sales, scount) != 0) {
        /* Rollback stock if sales write fails */
        free(sales);
        storage_unlock();
        if (err_buf) snprintf(err_buf, err_sz, "Failed to persist sale transaction");
        return -1;
    }
    free(sales);

    StockLog log;
    memset(&log, 0, sizeof(log));
    snprintf(log.product_id, sizeof(log.product_id), "%s", sale.product_id);
    snprintf(log.product_name, sizeof(log.product_name), "%s", sale.product_name);
    snprintf(log.action, sizeof(log.action), "%s", "SALE");
    log.delta = -quantity;
    log.qty_before = qty_before;
    log.qty_after = qty_after;
    snprintf(log.note, sizeof(log.note), "Invoice %s (%s)", sale.invoice_no, sale.customer_name);
    snprintf(log.actor, sizeof(log.actor), "%s", sale.sold_by);
    log.created_at = now;
    snprintf(log.timestamp, sizeof(log.timestamp), "%s", sale.timestamp);
    storage_append_stock_log(&log);

    storage_unlock();
    if (out_sale) *out_sale = sale;
    return 0;
}

int generateInvoice(int sale_id, const char *invoice_no, Sale *out_sale,
                    char *html_out, size_t html_sz, char *err_buf, size_t err_sz) {
    Sale *sales = NULL;
    size_t scount = 0;
    if (storage_read_sales(&sales, &scount) != 0) {
        if (err_buf) snprintf(err_buf, err_sz, "Failed to read sales database");
        return -1;
    }

    int idx = -1;
    for (size_t i = 0; i < scount; ++i) {
        if (sale_id > 0 && sales[i].sale_id == sale_id) {
            idx = (int)i;
            break;
        }
        if (invoice_no && *invoice_no &&
            cgi_strcasecmp(sales[i].invoice_no, invoice_no) == 0) {
            idx = (int)i;
            break;
        }
    }

    if (idx < 0) {
        free(sales);
        if (err_buf) snprintf(err_buf, err_sz, "Invoice not found");
        return -1;
    }

    Sale found = sales[idx];
    free(sales);

    if (out_sale) *out_sale = found;

    if (html_out && html_sz > 0) {
        AppSettings settings;
        storage_read_settings(&settings);

        char esc_company[256], esc_currency[32], esc_inv[64], esc_ts[64];
        char esc_cust[256], esc_pid[64], esc_pname[256], esc_cat[128], esc_sold_by[128];

        cgi_html_escape(settings.company_name, esc_company, sizeof(esc_company));
        cgi_html_escape(settings.currency, esc_currency, sizeof(esc_currency));
        cgi_html_escape(found.invoice_no, esc_inv, sizeof(esc_inv));
        cgi_html_escape(found.timestamp, esc_ts, sizeof(esc_ts));
        cgi_html_escape(found.customer_name, esc_cust, sizeof(esc_cust));
        cgi_html_escape(found.product_id, esc_pid, sizeof(esc_pid));
        cgi_html_escape(found.product_name, esc_pname, sizeof(esc_pname));
        cgi_html_escape(found.category, esc_cat, sizeof(esc_cat));
        cgi_html_escape(found.sold_by, esc_sold_by, sizeof(esc_sold_by));

        snprintf(html_out, html_sz,
            "<!DOCTYPE html><html lang=\"en\"><head><meta charset=\"UTF-8\">"
            "<title>Invoice %s</title>"
            "<style>body{font-family:Segoe UI,Arial,sans-serif;color:#0f172a;padding:32px;max-width:720px;margin:auto}"
            ".hdr{display:flex;justify-content:space-between;border-bottom:2px solid #2563eb;padding-bottom:16px;margin-bottom:24px}"
            "table{width:100%%;border-collapse:collapse;margin:20px 0}th,td{padding:12px;border-bottom:1px solid #e2e8f0;text-align:left}"
            "th{background:#f8fafc;color:#1e293b}.tot{text-align:right;margin-top:16px}.grand{font-size:1.25rem;font-weight:700;color:#2563eb}</style>"
            "</head><body>"
            "<div class=\"hdr\"><div><h1 style=\"margin:0;color:#0f172a\">%s</h1><p style=\"margin:4px 0;color:#64748b\">Official Sales Invoice</p></div>"
            "<div style=\"text-align:right\"><strong>%s</strong><br><span>Date: %s</span></div></div>"
            "<p><strong>Billed To:</strong> %s<br><strong>Processed By:</strong> %s</p>"
            "<table><thead><tr><th>Product ID</th><th>Product Name</th><th>Category</th><th>Qty</th><th>Unit Price</th><th>Subtotal</th></tr></thead>"
            "<tbody><tr><td>%s</td><td>%s</td><td>%s</td><td>%d</td><td>%s%.2f</td><td>%s%.2f</td></tr></tbody></table>"
            "<div class=\"tot\"><p>Subtotal: %s%.2f</p><p>Tax (%.2f%%): %s%.2f</p>"
            "<p class=\"grand\">Total Paid: %s%.2f</p></div>"
            "<p style=\"margin-top:32px;color:#64748b;font-size:12px\">Generated by Smart Inventory Management System (C CGI Backend)</p>"
            "</body></html>",
            esc_inv, esc_company, esc_inv, esc_ts, esc_cust, esc_sold_by,
            esc_pid, esc_pname, esc_cat, found.quantity,
            esc_currency, found.unit_price, esc_currency, found.subtotal,
            esc_currency, found.subtotal, found.tax_rate, esc_currency, found.tax_amount,
            esc_currency, found.total_price);
    }

    return 0;
}

int sales_list(Sale **out_sales, size_t *out_count, char *err_buf, size_t err_sz) {
    if (!out_sales || !out_count) return -1;
    if (storage_read_sales(out_sales, out_count) != 0) {
        if (err_buf) snprintf(err_buf, err_sz, "Failed to read sales database");
        return -1;
    }
    return 0;
}

void sales_print_json(FILE *out, const Sale *s) {
    fprintf(out, "{\"sale_id\":%d,\"invoice_no\":", s->sale_id);
    cgi_json_print_str(out, s->invoice_no);
    fputs(",\"product_id\":", out);
    cgi_json_print_str(out, s->product_id);
    fputs(",\"product_name\":", out);
    cgi_json_print_str(out, s->product_name);
    fputs(",\"category\":", out);
    cgi_json_print_str(out, s->category);
    fprintf(out, ",\"quantity\":%d,\"unit_price\":%.2f,\"subtotal\":%.2f,"
                 "\"tax_rate\":%.2f,\"tax_amount\":%.2f,\"total_price\":%.2f,\"customer_name\":",
            s->quantity, s->unit_price, s->subtotal, s->tax_rate, s->tax_amount, s->total_price);
    cgi_json_print_str(out, s->customer_name);
    fputs(",\"sold_by\":", out);
    cgi_json_print_str(out, s->sold_by);
    fputs(",\"date\":", out);
    cgi_json_print_str(out, s->date_str);
    fputs(",\"month\":", out);
    cgi_json_print_str(out, s->month_str);
    fputs(",\"timestamp\":", out);
    cgi_json_print_str(out, s->timestamp);
    fprintf(out, ",\"sold_at\":%lld}", s->sold_at);
}

void sales_print_json_array(FILE *out, const Sale *items, size_t count, size_t limit_newest) {
    fputc('[', out);
    size_t printed = 0;
    for (size_t i = count; i > 0; --i) {
        if (limit_newest > 0 && printed >= limit_newest) break;
        if (printed > 0) fputc(',', out);
        sales_print_json(out, &items[i - 1]);
        printed++;
    }
    fputc(']', out);
}
