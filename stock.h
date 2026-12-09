#ifndef STOCK_H
#define STOCK_H

#include "storage.h"
#include <stdio.h>

/* Add stock quantity to an existing product (amount > 0). */
int addStock(const char *product_id, int amount, const char *note,
             const char *actor, Product *out_updated, char *err_buf, size_t err_sz);

/* Reduce stock quantity from an existing product (amount > 0, prevents negative stock). */
int reduceStock(const char *product_id, int amount, const char *note,
                const char *actor, Product *out_updated, char *err_buf, size_t err_sz);

/* Retrieve all products at or below configurable minimum stock threshold. */
int getLowStockProducts(int min_stock_override, Product **out_products,
                        size_t *out_count, int *out_threshold,
                        char *err_buf, size_t err_sz);

/* Serialize stock logs to JSON. */
void stock_print_logs_json(FILE *out, const StockLog *logs, size_t count, size_t limit);

#endif /* STOCK_H */
