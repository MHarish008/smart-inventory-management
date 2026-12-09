#ifndef REPORTS_H
#define REPORTS_H

#include "storage.h"
#include <stdio.h>

typedef struct {
    int total_products;
    int total_stock_quantity;
    int total_sales_count;
    int total_units_sold;
    int low_stock_count;
    int out_of_stock_count;
    double subtotal_revenue;
    double total_tax;
    double total_revenue;
    double avg_order_value;
    double inventory_valuation;
} RevenueSummary;

/* Calculate revenue and inventory summary metrics directly from persistent data files. */
int calculateRevenue(RevenueSummary *out_summary, char *err_buf, size_t err_sz);

/* Generate complete dashboard JSON payload (KPIs, charts, recent sales, low stock). */
int reports_print_dashboard_json(FILE *out, char *err_buf, size_t err_sz);

/* Generate specific or comprehensive sales & analytics reports in JSON.
 * report_type: "all", "daily", "monthly", "revenue", "product_wise", "low_stock", "best_selling"
 */
int generateSalesReport(FILE *out, const char *report_type,
                        const char *date_filter, const char *month_filter,
                        char *err_buf, size_t err_sz);

#endif /* REPORTS_H */
