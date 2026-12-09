#define _CRT_SECURE_NO_WARNINGS
#include "auth.h"
#include "cgi_utils.h"
#include "product.h"
#include "reports.h"
#include "sales.h"
#include "stock.h"
#include "storage.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static int seed_sample_data(int force_overwrite) {
    auth_ensure_default_admin();

    Product *existing_p = NULL;
    size_t existing_pc = 0;
    if (!force_overwrite && storage_read_products(&existing_p, &existing_pc) == 0 && existing_pc > 0) {
        free(existing_p);
        printf("Sample data already exists (%lu products). Use --seed-force to reset.\n",
               (unsigned long)existing_pc);
        return 0;
    }
    free(existing_p);

    AppSettings settings;
    memset(&settings, 0, sizeof(settings));
    settings.min_stock_level = 10;
    settings.tax_rate = 5.0;
    snprintf(settings.company_name, sizeof(settings.company_name), "%s", "Smart Inventory Management System");
    snprintf(settings.currency, sizeof(settings.currency), "%s", "$");
    settings.updated_at = (long long)time(NULL);
    storage_write_settings(&settings);

    long long now = (long long)time(NULL);
    const long long DAY = 86400LL;

    typedef struct {
        const char *id;
        const char *name;
        const char *category;
        int qty;
        double price;
        const char *supplier;
    } SeedProd;

    static const SeedProd seed_prods[] = {
        {"PRD-1001", "Dell Latitude 5440 Laptop",     "Electronics",     24, 1149.00, "TechSource Global"},
        {"PRD-1002", "Logitech MX Master 3S Mouse",   "Accessories",     48,   99.50, "PeriLink Distributors"},
        {"PRD-1003", "Keychron K8 Mechanical Keyboard","Accessories",    32,  119.00, "PeriLink Distributors"},
        {"PRD-1004", "LG UltraFine 27-inch 4K Monitor","Electronics",     7,  449.00, "DisplayWorks Corp"},
        {"PRD-1005", "Cisco Catalyst 24-Port Switch", "Networking",       5,  689.00, "NetCore Systems"},
        {"PRD-1006", "Samsung 990 PRO 2TB NVMe SSD",  "Storage",         36,  169.00, "MemVault Supply"},
        {"PRD-1007", "TP-Link Wi-Fi 6E Mesh Router",  "Networking",      19,  229.00, "NetCore Systems"},
        {"PRD-1008", "Ergonomic Mesh Office Chair",   "Office Furniture",14,  329.00, "WorkSpace Direct"},
        {"PRD-1009", "Anker USB-C 100W GaN Charger",  "Accessories",     62,   59.00, "VoltEdge Supply"},
        {"PRD-1010", "APC Smart-UPS 1500VA Backup",   "Power & Cooling",  0,  399.00, "VoltEdge Supply"},
        {"PRD-1011", "HP LaserJet Pro MFP Printer",   "Office Equipment", 6,  379.00, "TechSource Global"},
        {"PRD-1012", "Synology 4-Bay NAS Enclosure",  "Storage",         11,  549.00, "MemVault Supply"}
    };

    size_t pcount = sizeof(seed_prods) / sizeof(seed_prods[0]);
    Product *products = calloc(pcount, sizeof(Product));
    for (size_t i = 0; i < pcount; ++i) {
        snprintf(products[i].id, sizeof(products[i].id), "%s", seed_prods[i].id);
        snprintf(products[i].name, sizeof(products[i].name), "%s", seed_prods[i].name);
        snprintf(products[i].category, sizeof(products[i].category), "%s", seed_prods[i].category);
        products[i].quantity = seed_prods[i].qty;
        products[i].price = seed_prods[i].price;
        snprintf(products[i].supplier, sizeof(products[i].supplier), "%s", seed_prods[i].supplier);
        products[i].created_at = now - 150 * DAY;
        products[i].updated_at = now - 2 * DAY;
    }
    storage_write_products(products, pcount);

    typedef struct {
        size_t prod_idx;
        int qty;
        const char *customer;
        int days_ago;
    } SeedSale;

    static const SeedSale seed_sales[] = {
        {0, 2, "Apex Solutions Ltd",    125},
        {1, 5, "Apex Solutions Ltd",    120},
        {5, 4, "CloudNine Labs",        102},
        {3, 3, "BluePeak Studio",        95},
        {2, 6, "NorthStar Consulting",   82},
        {6, 3, "Horizon Retail",         74},
        {8, 8, "Beacon University",      61},
        {0, 3, "Metro Logistics",        52},
        {7, 4, "BluePeak Studio",        44},
        {1, 7, "Walk-in Customer",       35},
        {5, 5, "CloudNine Labs",         27},
        {11,2, "DataSafe Inc",           19},
        {4, 2, "NetWave Telecom",        12},
        {8,10, "Beacon University",       6},
        {2, 4, "Summit Architecture",     2},
        {1, 3, "Walk-in Customer",        0}
    };

    size_t scount = sizeof(seed_sales) / sizeof(seed_sales[0]);
    Sale *sales = calloc(scount, sizeof(Sale));

    for (size_t i = 0; i < scount; ++i) {
        const Product *p = &products[seed_sales[i].prod_idx];
        long long ts = now - (long long)seed_sales[i].days_ago * DAY;
        struct tm tm_info;
        storage_localtime(ts, &tm_info);
        int yr = tm_info.tm_year + 1900;

        sales[i].sale_id = (int)(i + 1);
        snprintf(sales[i].invoice_no, sizeof(sales[i].invoice_no), "INV-%04d-%04d", yr, sales[i].sale_id);
        snprintf(sales[i].product_id, sizeof(sales[i].product_id), "%s", p->id);
        snprintf(sales[i].product_name, sizeof(sales[i].product_name), "%s", p->name);
        snprintf(sales[i].category, sizeof(sales[i].category), "%s", p->category);
        sales[i].quantity = seed_sales[i].qty;
        sales[i].unit_price = p->price;
        sales[i].subtotal = floor(p->price * seed_sales[i].qty * 100.0 + 0.5) / 100.0;
        sales[i].tax_rate = settings.tax_rate;
        sales[i].tax_amount = floor(sales[i].subtotal * (settings.tax_rate / 100.0) * 100.0 + 0.5) / 100.0;
        sales[i].total_price = floor((sales[i].subtotal + sales[i].tax_amount) * 100.0 + 0.5) / 100.0;
        snprintf(sales[i].customer_name, sizeof(sales[i].customer_name), "%s", seed_sales[i].customer);
        snprintf(sales[i].sold_by, sizeof(sales[i].sold_by), "%s", "admin");
        sales[i].sold_at = ts;
        storage_format_timestamp(ts, sales[i].timestamp, sizeof(sales[i].timestamp),
                                 sales[i].date_str, sizeof(sales[i].date_str),
                                 sales[i].month_str, sizeof(sales[i].month_str));
    }
    storage_write_sales(sales, scount);

    StockLog *logs = calloc(pcount, sizeof(StockLog));
    for (size_t i = 0; i < pcount; ++i) {
        logs[i].log_id = (int)(i + 1);
        snprintf(logs[i].product_id, sizeof(logs[i].product_id), "%s", products[i].id);
        snprintf(logs[i].product_name, sizeof(logs[i].product_name), "%s", products[i].name);
        snprintf(logs[i].action, sizeof(logs[i].action), "%s", "CREATE");
        logs[i].delta = products[i].quantity;
        logs[i].qty_before = 0;
        logs[i].qty_after = products[i].quantity;
        snprintf(logs[i].note, sizeof(logs[i].note), "%s", "Initial inventory catalog seed");
        snprintf(logs[i].actor, sizeof(logs[i].actor), "%s", "admin");
        logs[i].created_at = now - 30 * DAY;
        storage_format_timestamp(logs[i].created_at, logs[i].timestamp,
                                 sizeof(logs[i].timestamp), NULL, 0, NULL, 0);
    }
    /* Write stock logs via append helper on clean file */
    char log_path[MAX_PATH_LEN];
    if (storage_resolve_data_path("stock_log.dat", log_path, sizeof(log_path)) == 0) {
        remove(log_path);
    }
    for (size_t i = 0; i < pcount; ++i) {
        storage_append_stock_log(&logs[i]);
    }

    free(logs);
    free(products);
    free(sales);
    printf("Seeded %lu products and %lu sales into %s\n",
           (unsigned long)pcount, (unsigned long)scount, storage_get_data_dir());
    return 0;
}

static int is_https_request(void) {
    const char *xfp = getenv("HTTP_X_FORWARDED_PROTO");
    const char *https = getenv("HTTPS");
    if (xfp && cgi_strcasecmp(xfp, "https") == 0) return 1;
    if (https && cgi_strcasecmp(https, "on") == 0) return 1;
    return 0;
}

static void handle_health(void) {
    const char *ddir = storage_get_data_dir();
    if (!ddir || !*ddir) {
        cgi_send_error(503, "Service Unavailable", "Storage directory not ready");
        return;
    }
    cgi_send_headers(200, "OK", "application/json; charset=utf-8", NULL);
    fputs("{\"success\":true,\"status\":\"ok\",\"service\":\"smart-inventory\",\"storage\":\"ready\"}\n", stdout);
}

static void handle_login(const CgiRequest *req) {
    if (strcmp(req->method, "POST") != 0) {
        cgi_send_error(405, "Method Not Allowed", "POST required for login");
        return;
    }

    char username[MAX_USER_LEN];
    char err_buf[256];
    const char *raw_user = cgi_get_param(req, "username");
    const char *raw_pass = cgi_get_param(req, "password");

    if (cgi_validate_text(raw_user, username, sizeof(username), 1) != 0 ||
        !raw_pass || !*raw_pass) {
        cgi_send_error(400, "Bad Request", "Username and password are required");
        return;
    }

    UserSession sess;
    if (auth_login(username, raw_pass, &sess, err_buf, sizeof(err_buf)) != 0) {
        cgi_send_error(401, "Unauthorized", err_buf);
        return;
    }

    char cookie_hdr[256];
    snprintf(cookie_hdr, sizeof(cookie_hdr),
             "%s=%s; Path=/; Max-Age=%ld; HttpOnly; SameSite=Strict%s",
             SESSION_COOKIE_NAME, sess.token, SESSION_TTL_SECONDS,
             is_https_request() ? "; Secure" : "");

    cgi_send_headers(200, "OK", "application/json; charset=utf-8", cookie_hdr);
    fputs("{\"success\":true,\"message\":\"Login successful\",\"user\":{\"username\":", stdout);
    cgi_json_print_str(stdout, sess.username);
    fputs(",\"role\":", stdout);
    cgi_json_print_str(stdout, sess.role);
    fputs("},\"csrf_token\":", stdout);
    cgi_json_print_str(stdout, sess.csrf_token);
    fputs("}\n", stdout);
}

static void handle_logout(const CgiRequest *req) {
    char token[128];
    if (cgi_get_cookie(req, SESSION_COOKIE_NAME, token, sizeof(token)) == 0 && token[0]) {
        auth_logout(token);
    }

    char clear_cookie[160];
    snprintf(clear_cookie, sizeof(clear_cookie),
             "%s=; Path=/; Max-Age=0; HttpOnly; SameSite=Strict%s",
             SESSION_COOKIE_NAME,
             is_https_request() ? "; Secure" : "");

    cgi_send_headers(200, "OK", "application/json; charset=utf-8", clear_cookie);
    fputs("{\"success\":true,\"message\":\"Logged out successfully\"}\n", stdout);
}

static void handle_session_status(const CgiRequest *req) {
    UserSession sess;
    char err_buf[256];
    AppSettings settings;
    storage_read_settings(&settings);

    if (auth_verify_request(req, &sess, 0, err_buf, sizeof(err_buf)) != 0) {
        cgi_send_headers(200, "OK", "application/json; charset=utf-8", NULL);
        fputs("{\"success\":true,\"authenticated\":false,\"company_name\":", stdout);
        cgi_json_print_str(stdout, settings.company_name);
        fputs("}\n", stdout);
        return;
    }

    cgi_send_headers(200, "OK", "application/json; charset=utf-8", NULL);
    fputs("{\"success\":true,\"authenticated\":true,\"user\":{\"username\":", stdout);
    cgi_json_print_str(stdout, sess.username);
    fputs(",\"role\":", stdout);
    cgi_json_print_str(stdout, sess.role);
    fputs("},\"csrf_token\":", stdout);
    cgi_json_print_str(stdout, sess.csrf_token);
    fputs(",\"settings\":{\"min_stock_level\":", stdout);
    fprintf(stdout, "%d,\"tax_rate\":%.2f,\"company_name\":", settings.min_stock_level, settings.tax_rate);
    cgi_json_print_str(stdout, settings.company_name);
    fputs(",\"currency\":", stdout);
    cgi_json_print_str(stdout, settings.currency);
    fputs("}}\n", stdout);
}

static int parse_product_from_req(const CgiRequest *req, Product *out,
                                  char *err_buf, size_t err_sz) {
    memset(out, 0, sizeof(*out));
    const char *id = cgi_get_param(req, "id");
    const char *name = cgi_get_param(req, "name");
    const char *category = cgi_get_param(req, "category");
    const char *qty_s = cgi_get_param(req, "quantity");
    const char *price_s = cgi_get_param(req, "price");
    const char *supplier = cgi_get_param(req, "supplier");

    if (!id || !name || !category || !qty_s || !price_s || !supplier) {
        snprintf(err_buf, err_sz, "Missing required product fields");
        return -1;
    }
    snprintf(out->id, sizeof(out->id), "%s", id);
    snprintf(out->name, sizeof(out->name), "%s", name);
    snprintf(out->category, sizeof(out->category), "%s", category);
    snprintf(out->supplier, sizeof(out->supplier), "%s", supplier);

    if (cgi_parse_int(qty_s, &out->quantity) != 0) {
        snprintf(err_buf, err_sz, "Quantity must be a valid integer");
        return -1;
    }
    if (cgi_parse_double(price_s, &out->price) != 0) {
        snprintf(err_buf, err_sz, "Price must be a valid number");
        return -1;
    }
    return 0;
}

int main(int argc, char *argv[]) {
    if (storage_init(argc > 0 ? argv[0] : NULL) != 0) {
        if (getenv("REQUEST_METHOD") != NULL) {
            cgi_send_error(500, "Internal Server Error", "Failed to initialize data directory");
            return 1;
        }
        fprintf(stderr, "Failed to initialize data directory\n");
        return 1;
    }

    /* CLI mode for seeding sample data (never runs inside CGI HTTP requests) */
    if (getenv("REQUEST_METHOD") == NULL && argc > 1) {
        if (strcmp(argv[1], "--seed") == 0) {
            return seed_sample_data(0);
        }
        if (strcmp(argv[1], "--seed-force") == 0) {
            return seed_sample_data(1);
        }
    }

    auth_ensure_default_admin();

    CgiRequest req;
    char err_buf[256] = "";
    if (cgi_parse_request(&req, err_buf, sizeof(err_buf)) != 0) {
        cgi_send_error(400, "Bad Request", err_buf[0] ? err_buf : "Invalid request");
        return 0;
    }

    const char *action = cgi_get_param(&req, "action");
    if (!action || !*action) {
        cgi_send_error(400, "Bad Request", "Missing 'action' parameter");
        return 0;
    }

    /* Unauthenticated / health & auth-lifecycle routes */
    if (strcmp(action, "health") == 0) {
        handle_health();
        return 0;
    }
    if (strcmp(action, "login") == 0) {
        handle_login(&req);
        return 0;
    }
    if (strcmp(action, "logout") == 0) {
        handle_logout(&req);
        return 0;
    }
    if (strcmp(action, "session_status") == 0) {
        handle_session_status(&req);
        return 0;
    }

    /* All other routes require authenticated ADMIN session */
    int is_post = (strcmp(req.method, "POST") == 0);
    int is_put = (strcmp(req.method, "PUT") == 0);
    int is_delete = (strcmp(req.method, "DELETE") == 0);
    int is_mutating = (is_post || is_put || is_delete);
    UserSession sess;
    if (auth_verify_request(&req, &sess, is_mutating, err_buf, sizeof(err_buf)) != 0) {
        cgi_send_error(401, "Unauthorized", err_buf);
        return 0;
    }

    AppSettings settings;
    storage_read_settings(&settings);

    if (strcmp(action, "dashboard") == 0) {
        cgi_send_headers(200, "OK", "application/json; charset=utf-8", NULL);
        if (reports_print_dashboard_json(stdout, err_buf, sizeof(err_buf)) != 0) {
            /* Fallback should not normally trigger after headers */
        }
        return 0;
    }

    if (strcmp(action, "products") == 0 || strcmp(action, "view_products") == 0 ||
        strcmp(action, "search_product") == 0) {
        const char *q = cgi_get_param(&req, "q");
        const char *cat = cgi_get_param(&req, "category");
        Product *items = NULL;
        size_t count = 0;
        int rc;

        if (q && *q) {
            rc = searchProduct(q, &items, &count, err_buf, sizeof(err_buf));
        } else {
            rc = viewProducts(&items, &count, cat, err_buf, sizeof(err_buf));
        }
        if (rc != 0) {
            cgi_send_error(500, "Internal Server Error", err_buf);
            return 0;
        }

        cgi_send_headers(200, "OK", "application/json; charset=utf-8", NULL);
        fprintf(stdout, "{\"success\":true,\"min_stock_level\":%d,\"count\":%lu,\"products\":",
                settings.min_stock_level, (unsigned long)count);
        product_print_json_array(stdout, items, count, settings.min_stock_level);
        fputs("}\n", stdout);
        free(items);
        return 0;
    }

    if (strcmp(action, "add_product") == 0) {
        if (!is_post) { cgi_send_error(405, "Method Not Allowed", "POST required"); return 0; }
        Product p;
        if (parse_product_from_req(&req, &p, err_buf, sizeof(err_buf)) != 0 ||
            addProduct(&p, sess.username, err_buf, sizeof(err_buf)) != 0) {
            cgi_send_error(400, "Bad Request", err_buf);
            return 0;
        }
        cgi_send_headers(200, "OK", "application/json; charset=utf-8", NULL);
        fputs("{\"success\":true,\"message\":\"Product added successfully\"}\n", stdout);
        return 0;
    }

    if (strcmp(action, "update_product") == 0) {
        if (!is_post && !is_put) { cgi_send_error(405, "Method Not Allowed", "POST or PUT required"); return 0; }
        Product p;
        if (parse_product_from_req(&req, &p, err_buf, sizeof(err_buf)) != 0 ||
            updateProduct(&p, sess.username, err_buf, sizeof(err_buf)) != 0) {
            cgi_send_error(400, "Bad Request", err_buf);
            return 0;
        }
        cgi_send_headers(200, "OK", "application/json; charset=utf-8", NULL);
        fputs("{\"success\":true,\"message\":\"Product updated successfully\"}\n", stdout);
        return 0;
    }

    if (strcmp(action, "delete_product") == 0) {
        if (!is_post && !is_delete) { cgi_send_error(405, "Method Not Allowed", "POST or DELETE required"); return 0; }
        const char *id = cgi_get_param(&req, "id");
        if (deleteProduct(id, sess.username, err_buf, sizeof(err_buf)) != 0) {
            cgi_send_error(400, "Bad Request", err_buf);
            return 0;
        }
        cgi_send_headers(200, "OK", "application/json; charset=utf-8", NULL);
        fputs("{\"success\":true,\"message\":\"Product deleted successfully\"}\n", stdout);
        return 0;
    }

    if (strcmp(action, "add_stock") == 0 || strcmp(action, "reduce_stock") == 0) {
        if (!is_post) { cgi_send_error(405, "Method Not Allowed", "POST required"); return 0; }
        const char *id = cgi_get_param(&req, "id");
        const char *amt_s = cgi_get_param(&req, "amount");
        const char *note = cgi_get_param(&req, "note");
        int amount = 0;
        if (cgi_parse_int(amt_s, &amount) != 0) {
            cgi_send_error(400, "Bad Request", "Stock amount must be a valid integer");
            return 0;
        }
        Product updated;
        int rc = (strcmp(action, "add_stock") == 0)
            ? addStock(id, amount, note, sess.username, &updated, err_buf, sizeof(err_buf))
            : reduceStock(id, amount, note, sess.username, &updated, err_buf, sizeof(err_buf));
        if (rc != 0) {
            cgi_send_error(400, "Bad Request", err_buf);
            return 0;
        }
        cgi_send_headers(200, "OK", "application/json; charset=utf-8", NULL);
        fputs("{\"success\":true,\"message\":\"Stock updated successfully\",\"product\":", stdout);
        product_print_json(stdout, &updated, settings.min_stock_level);
        fputs("}\n", stdout);
        return 0;
    }

    if (strcmp(action, "low_stock") == 0) {
        int override_min = -1;
        const char *min_s = cgi_get_param(&req, "min_stock");
        if (min_s && *min_s && cgi_parse_int(min_s, &override_min) != 0) {
            cgi_send_error(400, "Bad Request", "Invalid min_stock value");
            return 0;
        }
        Product *low = NULL;
        size_t low_n = 0;
        int threshold = settings.min_stock_level;
        if (getLowStockProducts(override_min, &low, &low_n, &threshold, err_buf, sizeof(err_buf)) != 0) {
            cgi_send_error(500, "Internal Server Error", err_buf);
            return 0;
        }
        cgi_send_headers(200, "OK", "application/json; charset=utf-8", NULL);
        fprintf(stdout, "{\"success\":true,\"min_stock_level\":%d,\"count\":%lu,\"products\":",
                threshold, (unsigned long)low_n);
        product_print_json_array(stdout, low, low_n, threshold);
        fputs("}\n", stdout);
        free(low);
        return 0;
    }

    if (strcmp(action, "stock_logs") == 0) {
        StockLog *logs = NULL;
        size_t lcount = 0;
        if (storage_read_stock_logs(&logs, &lcount) != 0) {
            cgi_send_error(500, "Internal Server Error", "Failed to read stock logs");
            return 0;
        }
        int limit = 50;
        const char *lim_s = cgi_get_param(&req, "limit");
        if (lim_s && *lim_s) cgi_parse_int(lim_s, &limit);
        if (limit < 1) limit = 50;

        cgi_send_headers(200, "OK", "application/json; charset=utf-8", NULL);
        fprintf(stdout, "{\"success\":true,\"count\":%lu,\"logs\":", (unsigned long)lcount);
        stock_print_logs_json(stdout, logs, lcount, (size_t)limit);
        fputs("}\n", stdout);
        free(logs);
        return 0;
    }

    if (strcmp(action, "sell_product") == 0) {
        if (!is_post) { cgi_send_error(405, "Method Not Allowed", "POST required"); return 0; }
        const char *pid = cgi_get_param(&req, "product_id");
        const char *qty_s = cgi_get_param(&req, "quantity");
        const char *cust = cgi_get_param(&req, "customer_name");
        int qty = 0;
        if (cgi_parse_int(qty_s, &qty) != 0) {
            cgi_send_error(400, "Bad Request", "Sale quantity must be a valid integer");
            return 0;
        }
        Sale sale;
        if (sellProduct(pid, qty, cust, sess.username, &sale, err_buf, sizeof(err_buf)) != 0) {
            cgi_send_error(400, "Bad Request", err_buf);
            return 0;
        }
        cgi_send_headers(200, "OK", "application/json; charset=utf-8", NULL);
        fputs("{\"success\":true,\"message\":\"Sale completed and invoice generated\",\"sale\":", stdout);
        sales_print_json(stdout, &sale);
        fputs("}\n", stdout);
        return 0;
    }

    if (strcmp(action, "sales_list") == 0) {
        Sale *sales = NULL;
        size_t scount = 0;
        if (sales_list(&sales, &scount, err_buf, sizeof(err_buf)) != 0) {
            cgi_send_error(500, "Internal Server Error", err_buf);
            return 0;
        }
        int limit = 100;
        const char *lim_s = cgi_get_param(&req, "limit");
        if (lim_s && *lim_s) cgi_parse_int(lim_s, &limit);
        if (limit < 0) limit = 100;

        cgi_send_headers(200, "OK", "application/json; charset=utf-8", NULL);
        fprintf(stdout, "{\"success\":true,\"count\":%lu,\"sales\":", (unsigned long)scount);
        sales_print_json_array(stdout, sales, scount, (size_t)limit);
        fputs("}\n", stdout);
        free(sales);
        return 0;
    }

    if (strcmp(action, "invoice") == 0) {
        int sale_id = 0;
        const char *sid_s = cgi_get_param(&req, "sale_id");
        const char *inv_no = cgi_get_param(&req, "invoice_no");
        const char *fmt = cgi_get_param(&req, "format");
        if (sid_s && *sid_s && cgi_parse_int(sid_s, &sale_id) != 0) {
            cgi_send_error(400, "Bad Request", "Invalid sale_id");
            return 0;
        }
        Sale sale;
        int want_html = (fmt && strcmp(fmt, "html") == 0);
        char *html_buf = want_html ? malloc(8192) : NULL;
        if (generateInvoice(sale_id, inv_no, &sale, html_buf,
                            want_html ? 8192 : 0, err_buf, sizeof(err_buf)) != 0) {
            free(html_buf);
            cgi_send_error(404, "Not Found", err_buf);
            return 0;
        }
        if (want_html && html_buf) {
            cgi_send_headers(200, "OK", "text/html; charset=utf-8", NULL);
            fputs(html_buf, stdout);
            free(html_buf);
            return 0;
        }
        free(html_buf);
        cgi_send_headers(200, "OK", "application/json; charset=utf-8", NULL);
        fputs("{\"success\":true,\"company_name\":", stdout);
        cgi_json_print_str(stdout, settings.company_name);
        fputs(",\"currency\":", stdout);
        cgi_json_print_str(stdout, settings.currency);
        fputs(",\"invoice\":", stdout);
        sales_print_json(stdout, &sale);
        fputs("}\n", stdout);
        return 0;
    }

    if (strcmp(action, "reports") == 0) {
        const char *type = cgi_get_param(&req, "type");
        const char *date_f = cgi_get_param(&req, "date");
        const char *month_f = cgi_get_param(&req, "month");
        if (date_f && *date_f && cgi_validate_date(date_f) != 0) {
            cgi_send_error(400, "Bad Request", "Invalid date parameter (expected YYYY-MM-DD)");
            return 0;
        }
        if (month_f && *month_f && cgi_validate_month(month_f) != 0) {
            cgi_send_error(400, "Bad Request", "Invalid month parameter (expected YYYY-MM)");
            return 0;
        }
        cgi_send_headers(200, "OK", "application/json; charset=utf-8", NULL);
        generateSalesReport(stdout, type, date_f, month_f, err_buf, sizeof(err_buf));
        return 0;
    }

    if (strcmp(action, "revenue") == 0) {
        RevenueSummary rev;
        if (calculateRevenue(&rev, err_buf, sizeof(err_buf)) != 0) {
            cgi_send_error(500, "Internal Server Error", err_buf);
            return 0;
        }
        cgi_send_headers(200, "OK", "application/json; charset=utf-8", NULL);
        fprintf(stdout,
                "{\"success\":true,\"revenue\":{\"total_products\":%d,\"total_stock_quantity\":%d,"
                "\"total_sales\":%d,\"total_units_sold\":%d,\"low_stock_count\":%d,"
                "\"subtotal_revenue\":%.2f,\"total_tax\":%.2f,\"total_revenue\":%.2f,"
                "\"avg_order_value\":%.2f,\"inventory_valuation\":%.2f}}\n",
                rev.total_products, rev.total_stock_quantity, rev.total_sales_count,
                rev.total_units_sold, rev.low_stock_count, rev.subtotal_revenue,
                rev.total_tax, rev.total_revenue, rev.avg_order_value,
                rev.inventory_valuation);
        return 0;
    }

    if (strcmp(action, "get_settings") == 0) {
        Product *p = NULL; size_t pc = 0;
        Sale *s = NULL; size_t sc = 0;
        StockLog *l = NULL; size_t lc = 0;
        storage_read_products(&p, &pc);
        storage_read_sales(&s, &sc);
        storage_read_stock_logs(&l, &lc);
        free(p); free(s); free(l);

        cgi_send_headers(200, "OK", "application/json; charset=utf-8", NULL);
        fputs("{\"success\":true,\"settings\":{\"min_stock_level\":", stdout);
        fprintf(stdout, "%d,\"tax_rate\":%.2f,\"company_name\":",
                settings.min_stock_level, settings.tax_rate);
        cgi_json_print_str(stdout, settings.company_name);
        fputs(",\"currency\":", stdout);
        cgi_json_print_str(stdout, settings.currency);
        fprintf(stdout, "},\"stats\":{\"products_count\":%lu,\"sales_count\":%lu,\"logs_count\":%lu}}\n",
                (unsigned long)pc, (unsigned long)sc, (unsigned long)lc);
        return 0;
    }

    if (strcmp(action, "save_settings") == 0) {
        if (!is_post && !is_put) { cgi_send_error(405, "Method Not Allowed", "POST or PUT required"); return 0; }
        const char *min_s = cgi_get_param(&req, "min_stock_level");
        const char *tax_s = cgi_get_param(&req, "tax_rate");
        const char *cname = cgi_get_param(&req, "company_name");
        const char *curr = cgi_get_param(&req, "currency");

        int min_lvl = settings.min_stock_level;
        double tax = settings.tax_rate;
        char clean_name[MAX_NAME_LEN];
        char clean_curr[8];

        if (!min_s || cgi_parse_int(min_s, &min_lvl) != 0 || min_lvl < 0 || min_lvl > 100000) {
            cgi_send_error(400, "Bad Request", "Minimum stock level must be between 0 and 100,000");
            return 0;
        }
        if (!tax_s || cgi_parse_double(tax_s, &tax) != 0 || tax < 0.0 || tax > 50.0) {
            cgi_send_error(400, "Bad Request", "Tax rate must be between 0 and 50%");
            return 0;
        }
        if (cgi_validate_text(cname, clean_name, sizeof(clean_name), 1) != 0) {
            cgi_send_error(400, "Bad Request", "Valid company name is required");
            return 0;
        }
        if (cgi_validate_text(curr, clean_curr, sizeof(clean_curr), 1) != 0) {
            cgi_send_error(400, "Bad Request", "Valid currency symbol is required");
            return 0;
        }

        settings.min_stock_level = min_lvl;
        settings.tax_rate = tax;
        snprintf(settings.company_name, sizeof(settings.company_name), "%s", clean_name);
        snprintf(settings.currency, sizeof(settings.currency), "%s", clean_curr);
        settings.updated_at = (long long)time(NULL);

        if (storage_write_settings(&settings) != 0) {
            cgi_send_error(500, "Internal Server Error", "Failed to save settings");
            return 0;
        }
        cgi_send_headers(200, "OK", "application/json; charset=utf-8", NULL);
        fputs("{\"success\":true,\"message\":\"Settings updated successfully\"}\n", stdout);
        return 0;
    }

    if (strcmp(action, "change_password") == 0) {
        if (!is_post) { cgi_send_error(405, "Method Not Allowed", "POST required"); return 0; }
        const char *cur_pw = cgi_get_param(&req, "current_password");
        const char *new_pw = cgi_get_param(&req, "new_password");
        if (auth_change_password(sess.username, cur_pw, new_pw, err_buf, sizeof(err_buf)) != 0) {
            cgi_send_error(400, "Bad Request", err_buf);
            return 0;
        }
        cgi_send_headers(200, "OK", "application/json; charset=utf-8", NULL);
        fputs("{\"success\":true,\"message\":\"Administrator password updated\"}\n", stdout);
        return 0;
    }

    cgi_send_error(400, "Bad Request", "Unknown API action");
    return 0;
}
