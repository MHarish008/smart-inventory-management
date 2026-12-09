#ifndef SALES_H
#define SALES_H

#include "storage.h"
#include <stdio.h>

/* Process a product sale atomically: validate stock, deduct quantity, persist sale. */
int sellProduct(const char *product_id, int quantity, const char *customer_name,
                const char *actor, Sale *out_sale, char *err_buf, size_t err_sz);

/* Retrieve sale by sale_id or invoice_no and optionally render HTML-escaped invoice. */
int generateInvoice(int sale_id, const char *invoice_no, Sale *out_sale,
                    char *html_out, size_t html_sz, char *err_buf, size_t err_sz);

/* List sales ordered newest-first. */
int sales_list(Sale **out_sales, size_t *out_count, char *err_buf, size_t err_sz);

/* JSON serialization helpers */
void sales_print_json(FILE *out, const Sale *s);
void sales_print_json_array(FILE *out, const Sale *items, size_t count, size_t limit_newest);

#endif /* SALES_H */
