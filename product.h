#ifndef PRODUCT_H
#define PRODUCT_H

#include "storage.h"
#include <stdio.h>

/* Core Product CRUD functions */
int addProduct(const Product *input, const char *actor, char *err_buf, size_t err_sz);
int viewProducts(Product **out_products, size_t *out_count,
                 const char *category_filter, char *err_buf, size_t err_sz);
int searchProduct(const char *query, Product **out_products, size_t *out_count,
                  char *err_buf, size_t err_sz);
int updateProduct(const Product *updated, const char *actor, char *err_buf, size_t err_sz);
int deleteProduct(const char *id, const char *actor, char *err_buf, size_t err_sz);

/* JSON serialization helper */
void product_print_json(FILE *out, const Product *p, int min_stock_level);
void product_print_json_array(FILE *out, const Product *items, size_t count, int min_stock_level);

#endif /* PRODUCT_H */
