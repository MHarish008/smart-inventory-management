(() => {
  "use strict";

  const API_BASE = window.INVENTORY_API_BASE || "";
  const CRED_MODE = API_BASE ? "include" : "same-origin";

  const REST_GET_ROUTES = {
    session_status: "/api/auth/session",
    dashboard: "/api/dashboard",
    products: "/api/products",
    low_stock: "/api/stock/low",
    stock_logs: "/api/stock/logs",
    sales_list: "/api/sales",
    invoice: "/api/invoices",
    reports: "/api/reports",
    revenue: "/api/revenue",
    get_settings: "/api/settings"
  };

  const REST_MUTATE_ROUTES = {
    login: { method: "POST", path: "/api/auth/login" },
    logout: { method: "POST", path: "/api/auth/logout" },
    change_password: { method: "POST", path: "/api/auth/password" },
    add_product: { method: "POST", path: "/api/products" },
    update_product: { method: "PUT", path: "/api/products" },
    delete_product: { method: "DELETE", path: "/api/products" },
    add_stock: { method: "POST", path: "/api/stock/add" },
    reduce_stock: { method: "POST", path: "/api/stock/reduce" },
    sell_product: { method: "POST", path: "/api/sales" },
    save_settings: { method: "PUT", path: "/api/settings" }
  };

  const state = {
    user: null,
    csrfToken: "",
    settings: {
      min_stock_level: 10,
      tax_rate: 5.0,
      company_name: "SMART INVENTORY MANAGEMENT SYSTEM",
      currency: "$"
    },
    charts: {}
  };

  /* ---------------- Utilities ---------------- */

  function escapeHtml(str) {
    if (str === null || str === undefined) return "";
    return String(str)
      .replace(/&/g, "&amp;")
      .replace(/</g, "&lt;")
      .replace(/>/g, "&gt;")
      .replace(/"/g, "&quot;")
      .replace(/'/g, "&#39;");
  }

  function formatMoney(amount) {
    const cur = state.settings.currency || "$";
    const num = Number(amount || 0);
    return `${cur}${num.toLocaleString(undefined, {
      minimumFractionDigits: 2,
      maximumFractionDigits: 2
    })}`;
  }

  function showToast(message, type = "info") {
    let container = document.getElementById("toastContainer");
    if (!container) {
      container = document.createElement("div");
      container.id = "toastContainer";
      container.className = "toast-container-custom";
      document.body.appendChild(container);
    }
    const el = document.createElement("div");
    el.className = `toast-msg ${type}`;
    el.innerHTML = `<span>${escapeHtml(message)}</span>
      <button type="button" class="btn-close btn-close-white btn-sm" aria-label="Close"></button>`;
    el.querySelector("button").addEventListener("click", () => el.remove());
    container.appendChild(el);
    setTimeout(() => el.remove(), 4200);
  }

  function statusBadge(status) {
    if (status === "OUT_OF_STOCK") {
      return '<span class="status-badge badge-out-stock">Out of Stock</span>';
    }
    if (status === "LOW_STOCK") {
      return '<span class="status-badge badge-low-stock">Low Stock</span>';
    }
    return '<span class="status-badge badge-in-stock">In Stock</span>';
  }

  async function apiGet(action, params = {}) {
    const route = REST_GET_ROUTES[action];
    const qs = new URLSearchParams(params);
    const url = route
      ? `${API_BASE}${route}${qs.toString() ? `?${qs.toString()}` : ""}`
      : `${API_BASE}/cgi-bin/inventory.cgi?${new URLSearchParams({ action, ...params }).toString()}`;
    const res = await fetch(url, {
      method: "GET",
      credentials: CRED_MODE,
      cache: "no-store"
    });
    const data = await res.json().catch(() => ({
      success: false,
      error: "Invalid server response"
    }));
    if (res.status === 401 && document.body.dataset.page !== "login") {
      window.location.href = "index.html";
      throw new Error("Session expired");
    }
    if (!res.ok || data.success === false) {
      throw new Error(data.error || `Request failed (${res.status})`);
    }
    return data;
  }

  async function apiPost(action, body = {}) {
    const spec = REST_MUTATE_ROUTES[action] || {
      method: "POST",
      path: `/cgi-bin/inventory.cgi?${new URLSearchParams({ action }).toString()}`
    };
    const headers = { "Content-Type": "application/json" };
    if (state.csrfToken) {
      headers["X-CSRF-Token"] = state.csrfToken;
    }
    const res = await fetch(`${API_BASE}${spec.path}`, {
      method: spec.method,
      credentials: CRED_MODE,
      headers,
      body: JSON.stringify(body)
    });
    const data = await res.json().catch(() => ({
      success: false,
      error: "Invalid server response"
    }));
    if (res.status === 401 && action !== "login") {
      window.location.href = "index.html";
      throw new Error("Session expired");
    }
    if (!res.ok || data.success === false) {
      throw new Error(data.error || `Request failed (${res.status})`);
    }
    return data;
  }

  function destroyChart(key) {
    if (state.charts[key]) {
      state.charts[key].destroy();
      delete state.charts[key];
    }
  }

  /* ---------------- Shared Shell (Sidebar + Topbar) ---------------- */

  const NAV_ITEMS = [
    {
      page: "dashboard",
      href: "dashboard.html",
      label: "Dashboard",
      icon: `<svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2"><rect x="3" y="3" width="7" height="9" rx="1.5"/><rect x="14" y="3" width="7" height="5" rx="1.5"/><rect x="14" y="12" width="7" height="9" rx="1.5"/><rect x="3" y="16" width="7" height="5" rx="1.5"/></svg>`
    },
    {
      page: "products",
      href: "products.html",
      label: "Products",
      icon: `<svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2"><path d="M21 16V8a2 2 0 0 0-1-1.73l-7-4a2 2 0 0 0-2 0l-7 4A2 2 0 0 0 3 8v8a2 2 0 0 0 1 1.73l7 4a2 2 0 0 0 2 0l7-4A2 2 0 0 0 21 16z"/><path d="M3.27 6.96L12 12.01l8.73-5.05"/><path d="M12 22.08V12"/></svg>`
    },
    {
      page: "stock",
      href: "stock.html",
      label: "Stock Management",
      icon: `<svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2"><path d="M3 9l9-7 9 7v11a2 2 0 0 1-2 2H5a2 2 0 0 1-2-2z"/><polyline points="9 22 9 12 15 12 15 22"/></svg>`
    },
    {
      page: "sales",
      href: "sales.html",
      label: "Sales & Billing",
      icon: `<svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2"><path d="M14 2H6a2 2 0 0 0-2 2v16a2 2 0 0 0 2 2h12a2 2 0 0 0 2-2V8z"/><polyline points="14 2 14 8 20 8"/><line x1="16" y1="13" x2="8" y2="13"/><line x1="16" y1="17" x2="8" y2="17"/></svg>`
    },
    {
      page: "reports",
      href: "reports.html",
      label: "Reports",
      icon: `<svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2"><line x1="18" y1="20" x2="18" y2="10"/><line x1="12" y1="20" x2="12" y2="4"/><line x1="6" y1="20" x2="6" y2="14"/></svg>`
    },
    {
      page: "settings",
      href: "settings.html",
      label: "Settings",
      icon: `<svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2"><circle cx="12" cy="12" r="3"/><path d="M19.4 15a1.65 1.65 0 0 0 .33 1.82l.06.06a2 2 0 1 1-2.83 2.83l-.06-.06a1.65 1.65 0 0 0-1.82-.33 1.65 1.65 0 0 0-1 1.51V21a2 2 0 1 1-4 0v-.09A1.65 1.65 0 0 0 9 19.4a1.65 1.65 0 0 0-1.82.33l-.06.06a2 2 0 1 1-2.83-2.83l.06-.06a1.65 1.65 0 0 0 .33-1.82 1.65 1.65 0 0 0-1.51-1H3a2 2 0 1 1 0-4h.09A1.65 1.65 0 0 0 4.6 9a1.65 1.65 0 0 0-.33-1.82l-.06-.06a2 2 0 1 1 2.83-2.83l.06.06a1.65 1.65 0 0 0 1.82.33H9a1.65 1.65 0 0 0 1-1.51V3a2 2 0 1 1 4 0v.09a1.65 1.65 0 0 0 1 1.51 1.65 1.65 0 0 0 1.82-.33l.06-.06a2 2 0 1 1 2.83 2.83l-.06.06a1.65 1.65 0 0 0-.33 1.82V9a1.65 1.65 0 0 0 1.51 1H21a2 2 0 1 1 0 4h-.09a1.65 1.65 0 0 0-1.51 1z"/></svg>`
    }
  ];

  function renderShell(activePage, pageTitle) {
    const sidebarEl = document.getElementById("appSidebar");
    const topbarEl = document.getElementById("appTopbar");
    const backdropEl = document.getElementById("sidebarBackdrop");

    if (sidebarEl) {
      const linksHtml = NAV_ITEMS.map((item) => `
        <a href="${item.href}" class="sidebar-link ${item.page === activePage ? "active" : ""}">
          ${item.icon}
          <span>${escapeHtml(item.label)}</span>
        </a>
      `).join("");

      sidebarEl.innerHTML = `
        <div class="sidebar-brand">
          <img src="assets/logo.svg" alt="Logo">
          <div>
            <div class="sidebar-brand-title">SMART INVENTORY</div>
            <div class="sidebar-brand-sub">Management System</div>
          </div>
        </div>
        <nav class="sidebar-nav">
          <div class="nav-section-label">Navigation</div>
          ${linksHtml}
        </nav>
        <div class="sidebar-footer">
          <button type="button" id="logoutBtn" class="sidebar-link logout-link">
            <svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2"><path d="M9 21H5a2 2 0 0 1-2-2V5a2 2 0 0 1 2-2h4"/><polyline points="16 17 21 12 16 7"/><line x1="21" y1="12" x2="9" y2="12"/></svg>
            <span>Logout</span>
          </button>
        </div>
      `;

      document.getElementById("logoutBtn").addEventListener("click", async () => {
        try {
          await apiPost("logout", {});
        } catch (_) {
          /* ignore */
        }
        window.location.href = "index.html";
      });
    }

    if (topbarEl) {
      const uname = state.user?.username || "admin";
      topbarEl.innerHTML = `
        <div class="topbar-left">
          <button type="button" class="mobile-menu-btn" id="mobileMenuBtn" aria-label="Toggle Menu">
            <svg width="20" height="20" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2"><line x1="3" y1="12" x2="21" y2="12"/><line x1="3" y1="6" x2="21" y2="6"/><line x1="3" y1="18" x2="21" y2="18"/></svg>
          </button>
          <h1 class="page-title">${escapeHtml(pageTitle)}</h1>
        </div>
        <form class="topbar-search" id="globalSearchForm">
          <svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2"><circle cx="11" cy="11" r="8"/><line x1="21" y1="21" x2="16.65" y2="16.65"/></svg>
          <input type="search" id="globalSearchInput" placeholder="Search products by ID or name...">
        </form>
        <div class="topbar-actions">
          <div class="notif-wrapper">
            <button type="button" class="notif-btn" id="notifToggleBtn" aria-label="Low stock alerts">
              <svg width="19" height="19" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2"><path d="M18 8A6 6 0 0 0 6 8c0 7-3 9-3 9h18s-3-2-3-9"/><path d="M13.73 21a2 2 0 0 1-3.46 0"/></svg>
              <span class="notif-badge d-none" id="notifBadge">0</span>
            </button>
            <div class="notif-dropdown" id="notifDropdown">
              <div class="notif-header">
                <span>Low Stock Notifications</span>
                <a href="stock.html" class="text-info text-decoration-none small">Manage</a>
              </div>
              <div class="notif-list" id="notifList">
                <div class="p-3 text-muted small">Loading alerts...</div>
              </div>
            </div>
          </div>
          <div class="user-pill">
            <div class="user-avatar">${escapeHtml(uname.charAt(0).toUpperCase())}</div>
            <div class="d-none d-sm-block">
              <div class="fw-semibold small lh-1">${escapeHtml(uname)}</div>
              <div class="text-muted" style="font-size:11px;">Administrator</div>
            </div>
          </div>
        </div>
      `;

      const menuBtn = document.getElementById("mobileMenuBtn");
      menuBtn?.addEventListener("click", () => {
        sidebarEl?.classList.toggle("open");
        backdropEl?.classList.toggle("open");
      });
      backdropEl?.addEventListener("click", () => {
        sidebarEl?.classList.remove("open");
        backdropEl?.classList.remove("open");
      });

      const notifBtn = document.getElementById("notifToggleBtn");
      const notifDd = document.getElementById("notifDropdown");
      notifBtn?.addEventListener("click", (e) => {
        e.stopPropagation();
        notifDd.classList.toggle("open");
      });
      document.addEventListener("click", (e) => {
        if (notifDd && !notifDd.contains(e.target) && e.target !== notifBtn) {
          notifDd.classList.remove("open");
        }
      });

      document.getElementById("globalSearchForm")?.addEventListener("submit", (e) => {
        e.preventDefault();
        const q = document.getElementById("globalSearchInput").value.trim();
        if (activePage === "products") {
          const prodSearch = document.getElementById("productSearchInput");
          if (prodSearch) {
            prodSearch.value = q;
            prodSearch.dispatchEvent(new Event("input"));
            return;
          }
        }
        window.location.href = `products.html${q ? `?q=${encodeURIComponent(q)}` : ""}`;
      });
    }
  }

  async function refreshNotifications() {
    const badge = document.getElementById("notifBadge");
    const list = document.getElementById("notifList");
    if (!badge || !list) return;

    try {
      const data = await apiGet("low_stock");
      const items = data.products || [];
      if (items.length > 0) {
        badge.textContent = items.length;
        badge.classList.remove("d-none");
        list.innerHTML = items.map((p) => `
          <div class="notif-item">
            <div>
              <div class="fw-semibold">${escapeHtml(p.name)}</div>
              <div class="text-muted" style="font-size:12px;">${escapeHtml(p.id)} &middot; ${escapeHtml(p.category)}</div>
            </div>
            <div class="text-end">
              <div class="fw-bold ${p.quantity === 0 ? "text-danger" : "text-warning"}">${p.quantity} left</div>
              <a href="stock.html?restock=${encodeURIComponent(p.id)}" class="small text-primary text-decoration-none">Restock</a>
            </div>
          </div>
        `).join("");
      } else {
        badge.classList.add("d-none");
        list.innerHTML = `<div class="p-3 text-success small fw-medium">All products are above minimum stock (${data.min_stock_level} units).</div>`;
      }
    } catch (_) {
      list.innerHTML = `<div class="p-3 text-muted small">Unable to load alerts.</div>`;
    }
  }

  /* ---------------- Shared Invoice Modal ---------------- */

  async function openInvoiceModal(saleId) {
    try {
      const data = await apiGet("invoice", { sale_id: saleId });
      const inv = data.invoice;
      let modalEl = document.getElementById("sharedInvoiceModal");
      if (!modalEl) {
        modalEl = document.createElement("div");
        modalEl.id = "sharedInvoiceModal";
        modalEl.className = "modal fade";
        modalEl.tabIndex = -1;
        modalEl.innerHTML = `
          <div class="modal-dialog modal-lg modal-dialog-centered">
            <div class="modal-content border-0 shadow-lg rounded-4 overflow-hidden">
              <div class="modal-header bg-dark text-white">
                <h5 class="modal-title fw-bold">Sales Invoice</h5>
                <button type="button" class="btn-close btn-close-white" data-bs-dismiss="modal"></button>
              </div>
              <div class="modal-body p-4" id="sharedInvoiceBody"></div>
              <div class="modal-footer bg-light">
                <a id="openCgiHtmlInvoiceBtn" target="_blank" class="btn btn-outline-primary">Open C-HTML Invoice</a>
                <button type="button" id="printInvoiceModalBtn" class="btn btn-primary-navy">Print Invoice</button>
                <button type="button" class="btn btn-secondary" data-bs-dismiss="modal">Close</button>
              </div>
            </div>
          </div>`;
        document.body.appendChild(modalEl);
        document.getElementById("printInvoiceModalBtn").addEventListener("click", () => {
          const content = document.getElementById("sharedInvoiceBody").innerHTML;
          const win = window.open("", "_blank", "width=780,height=650");
          if (win) {
            win.document.write(`<!DOCTYPE html><html><head><title>Invoice ${escapeHtml(inv.invoice_no)}</title>
              <link href="https://cdn.jsdelivr.net/npm/bootstrap@5.3.3/dist/css/bootstrap.min.css" rel="stylesheet">
              </head><body class="p-4">${content}</body></html>`);
            win.document.close();
            win.focus();
            setTimeout(() => win.print(), 250);
          }
        });
      }

      document.getElementById("sharedInvoiceBody").innerHTML = `
        <div class="d-flex justify-content-between align-items-start border-bottom pb-3 mb-3">
          <div>
            <h4 class="fw-bold text-primary mb-1">${escapeHtml(data.company_name || state.settings.company_name)}</h4>
            <div class="text-muted small">Official Tax Invoice</div>
          </div>
          <div class="text-end">
            <div class="fs-5 fw-bold">${escapeHtml(inv.invoice_no)}</div>
            <div class="text-muted small">${escapeHtml(inv.timestamp)}</div>
          </div>
        </div>
        <div class="row mb-3 small">
          <div class="col-sm-6">
            <div class="text-muted">Billed To</div>
            <div class="fw-semibold fs-6">${escapeHtml(inv.customer_name)}</div>
          </div>
          <div class="col-sm-6 text-sm-end">
            <div class="text-muted">Processed By</div>
            <div class="fw-semibold">${escapeHtml(inv.sold_by)}</div>
          </div>
        </div>
        <div class="table-responsive border rounded-3 mb-3">
          <table class="table table-modern mb-0">
            <thead><tr><th>Product ID</th><th>Product</th><th>Qty</th><th>Unit Price</th><th class="text-end">Subtotal</th></tr></thead>
            <tbody>
              <tr>
                <td class="fw-semibold">${escapeHtml(inv.product_id)}</td>
                <td>${escapeHtml(inv.product_name)}<div class="text-muted small">${escapeHtml(inv.category)}</div></td>
                <td>${inv.quantity}</td>
                <td>${formatMoney(inv.unit_price)}</td>
                <td class="text-end fw-semibold">${formatMoney(inv.subtotal)}</td>
              </tr>
            </tbody>
          </table>
        </div>
        <div class="d-flex justify-content-end">
          <div style="min-width: 240px;">
            <div class="d-flex justify-content-between mb-1"><span>Subtotal:</span><span>${formatMoney(inv.subtotal)}</span></div>
            <div class="d-flex justify-content-between mb-2"><span>Tax (${Number(inv.tax_rate).toFixed(2)}%):</span><span>${formatMoney(inv.tax_amount)}</span></div>
            <div class="d-flex justify-content-between border-top pt-2 fs-5 fw-bold text-primary">
              <span>Total Paid:</span><span>${formatMoney(inv.total_price)}</span>
            </div>
          </div>
        </div>
      `;

      document.getElementById("openCgiHtmlInvoiceBtn").href =
        `${API_BASE}/api/invoices?format=html&sale_id=${encodeURIComponent(inv.sale_id)}`;

      const modal = bootstrap.Modal.getOrCreateInstance(modalEl);
      modal.show();
    } catch (err) {
      showToast(err.message, "error");
    }
  }

  /* ---------------- Page 1: Login ---------------- */

  async function initLoginPage() {
    try {
      const status = await apiGet("session_status");
      if (status.authenticated) {
        window.location.href = "dashboard.html";
        return;
      }
    } catch (_) {
      /* continue to login form */
    }

    const form = document.getElementById("loginForm");
    const errBox = document.getElementById("loginError");
    const btn = document.getElementById("loginSubmitBtn");

    form?.addEventListener("submit", async (e) => {
      e.preventDefault();
      errBox.classList.add("d-none");
      btn.disabled = true;
      btn.textContent = "Signing in...";

      try {
        const username = document.getElementById("usernameInput").value.trim();
        const password = document.getElementById("passwordInput").value;
        await apiPost("login", { username, password });
        window.location.href = "dashboard.html";
      } catch (err) {
        errBox.textContent = err.message;
        errBox.classList.remove("d-none");
        btn.disabled = false;
        btn.textContent = "Sign In to Dashboard";
      }
    });
  }

  /* ---------------- Page 2: Dashboard ---------------- */

  async function initDashboardPage() {
    try {
      const data = await apiGet("dashboard");
      const s = data.summary;

      document.getElementById("kpiTotalProducts").textContent = s.total_products;
      document.getElementById("kpiTotalStock").textContent = s.total_stock_quantity.toLocaleString();
      document.getElementById("kpiTotalSales").textContent = s.total_sales;
      document.getElementById("kpiTotalRevenue").textContent = formatMoney(s.total_revenue);
      document.getElementById("kpiLowStock").textContent = s.low_stock_products;
      document.getElementById("kpiStockValue").textContent = `Valuation: ${formatMoney(s.inventory_valuation)}`;
      document.getElementById("kpiUnitsSold").textContent = `${s.total_units_sold} total units sold`;
      document.getElementById("kpiOutStock").textContent = `${s.out_of_stock_products} out of stock`;

      renderDashboardCharts(data);

      const txBody = document.getElementById("recentTransactionsBody");
      const txs = data.recent_transactions || [];
      txBody.innerHTML = txs.length
        ? txs.map((t) => `
          <tr>
            <td><button type="button" class="btn btn-link btn-sm p-0 fw-semibold view-inv-btn" data-sale-id="${t.sale_id}">${escapeHtml(t.invoice_no)}</button></td>
            <td>${escapeHtml(t.product_name)}</td>
            <td>${escapeHtml(t.customer_name)}</td>
            <td>${t.quantity}</td>
            <td class="fw-semibold text-primary">${formatMoney(t.total_price)}</td>
            <td class="text-muted small">${escapeHtml(t.timestamp)}</td>
          </tr>`).join("")
        : `<tr><td colspan="6" class="text-center text-muted py-4">No sales recorded yet.</td></tr>`;

      txBody.querySelectorAll(".view-inv-btn").forEach((btn) => {
        btn.addEventListener("click", () => openInvoiceModal(btn.dataset.saleId));
      });

      const lowBody = document.getElementById("dashboardLowStockBody");
      const lows = data.low_stock_items || [];
      lowBody.innerHTML = lows.length
        ? lows.slice(0, 6).map((p) => `
          <tr>
            <td class="fw-semibold">${escapeHtml(p.id)}</td>
            <td>${escapeHtml(p.name)}</td>
            <td class="fw-bold ${p.quantity === 0 ? "text-danger" : "text-warning"}">${p.quantity}</td>
            <td>${statusBadge(p.status)}</td>
          </tr>`).join("")
        : `<tr><td colspan="4" class="text-center text-success py-4">All inventory levels are healthy.</td></tr>`;
    } catch (err) {
      showToast(err.message, "error");
    }
  }

  function renderDashboardCharts(data) {
    if (typeof Chart === "undefined") return;

    const monthly = data.monthly_sales || [];
    destroyChart("monthlySales");
    state.charts.monthlySales = new Chart(document.getElementById("monthlySalesChart"), {
      type: "bar",
      data: {
        labels: monthly.map((m) => m.month),
        datasets: [
          {
            label: `Revenue (${state.settings.currency})`,
            data: monthly.map((m) => m.revenue),
            backgroundColor: "rgba(37, 99, 235, 0.85)",
            borderRadius: 8
          },
          {
            label: "Units Sold",
            data: monthly.map((m) => m.quantity),
            type: "line",
            borderColor: "#0f172a",
            backgroundColor: "#0f172a",
            tension: 0.3,
            yAxisID: "y1"
          }
        ]
      },
      options: {
        responsive: true,
        maintainAspectRatio: false,
        scales: {
          y: { beginAtZero: true },
          y1: { beginAtZero: true, position: "right", grid: { drawOnChartArea: false } }
        }
      }
    });

    const cats = data.stock_overview || [];
    destroyChart("stockOverview");
    state.charts.stockOverview = new Chart(document.getElementById("stockOverviewChart"), {
      type: "doughnut",
      data: {
        labels: cats.map((c) => c.category),
        datasets: [{
          data: cats.map((c) => c.quantity),
          backgroundColor: ["#0f172a", "#2563eb", "#3b82f6", "#38bdf8", "#10b981", "#f59e0b", "#6366f1"]
        }]
      },
      options: {
        responsive: true,
        maintainAspectRatio: false,
        plugins: { legend: { position: "bottom" } }
      }
    });

    const best = data.best_selling || [];
    destroyChart("bestSelling");
    state.charts.bestSelling = new Chart(document.getElementById("bestSellingChart"), {
      type: "bar",
      data: {
        labels: best.map((b) => b.product_name),
        datasets: [{
          label: "Units Sold",
          data: best.map((b) => b.units_sold),
          backgroundColor: "#1e3a8a",
          borderRadius: 6
        }]
      },
      options: {
        indexAxis: "y",
        responsive: true,
        maintainAspectRatio: false,
        plugins: { legend: { display: false } }
      }
    });
  }

  /* ---------------- Page 3: Products ---------------- */

  async function initProductsPage() {
    let currentProducts = [];
    const searchInput = document.getElementById("productSearchInput");
    const categorySelect = document.getElementById("productCategoryFilter");
    const tbody = document.getElementById("productsTableBody");
    const modalEl = document.getElementById("productModal");
    const modal = bootstrap.Modal.getOrCreateInstance(modalEl);
    const deleteModalEl = document.getElementById("deleteProductModal");
    const deleteModal = bootstrap.Modal.getOrCreateInstance(deleteModalEl);

    const urlQ = new URLSearchParams(window.location.search).get("q");
    if (urlQ) searchInput.value = urlQ;

    async function loadProducts() {
      const q = searchInput.value.trim();
      const cat = categorySelect.value;
      try {
        const params = {};
        if (q) params.q = q;
        else if (cat && cat !== "ALL") params.category = cat;

        const data = await apiGet("products", params);
        currentProducts = data.products || [];
        renderTable(currentProducts);

        if (!q && cat === "ALL") {
          const cats = [...new Set(currentProducts.map((p) => p.category))].sort();
          const prev = categorySelect.value;
          categorySelect.innerHTML = `<option value="ALL">All Categories</option>` +
            cats.map((c) => `<option value="${escapeHtml(c)}">${escapeHtml(c)}</option>`).join("");
          categorySelect.value = cats.includes(prev) ? prev : "ALL";
        }
      } catch (err) {
        showToast(err.message, "error");
      }
    }

    function renderTable(items) {
      document.getElementById("productsCountBadge").textContent = `${items.length} products`;
      tbody.innerHTML = items.length
        ? items.map((p) => `
          <tr>
            <td class="fw-bold text-primary">${escapeHtml(p.id)}</td>
            <td class="fw-semibold">${escapeHtml(p.name)}</td>
            <td><span class="badge bg-light text-dark border">${escapeHtml(p.category)}</span></td>
            <td>${p.quantity}</td>
            <td>${formatMoney(p.price)}</td>
            <td>${escapeHtml(p.supplier)}</td>
            <td>${statusBadge(p.status)}</td>
            <td class="text-end text-nowrap">
              <button type="button" class="btn btn-sm btn-outline-primary me-1 edit-prod-btn" data-id="${escapeHtml(p.id)}">Edit</button>
              <button type="button" class="btn btn-sm btn-outline-danger del-prod-btn" data-id="${escapeHtml(p.id)}" data-name="${escapeHtml(p.name)}">Delete</button>
            </td>
          </tr>`).join("")
        : `<tr><td colspan="8" class="text-center text-muted py-4">No matching products found.</td></tr>`;

      tbody.querySelectorAll(".edit-prod-btn").forEach((btn) => {
        btn.addEventListener("click", () => {
          const p = currentProducts.find((x) => x.id === btn.dataset.id);
          if (!p) return;
          document.getElementById("productModalTitle").textContent = "Update Product";
          document.getElementById("productFormMode").value = "edit";
          const idInp = document.getElementById("prodIdInput");
          idInp.value = p.id;
          idInp.readOnly = true;
          document.getElementById("prodNameInput").value = p.name;
          document.getElementById("prodCategoryInput").value = p.category;
          document.getElementById("prodQtyInput").value = p.quantity;
          document.getElementById("prodPriceInput").value = p.price;
          document.getElementById("prodSupplierInput").value = p.supplier;
          modal.show();
        });
      });

      tbody.querySelectorAll(".del-prod-btn").forEach((btn) => {
        btn.addEventListener("click", () => {
          document.getElementById("deleteProdId").value = btn.dataset.id;
          document.getElementById("deleteProdLabel").textContent =
            `${btn.dataset.name} (${btn.dataset.id})`;
          deleteModal.show();
        });
      });
    }

    document.getElementById("addProductBtn").addEventListener("click", () => {
      document.getElementById("productModalTitle").textContent = "Add New Product";
      document.getElementById("productFormMode").value = "add";
      document.getElementById("productForm").reset();
      document.getElementById("prodIdInput").readOnly = false;
      modal.show();
    });

    document.getElementById("productForm").addEventListener("submit", async (e) => {
      e.preventDefault();
      const mode = document.getElementById("productFormMode").value;
      const payload = {
        id: document.getElementById("prodIdInput").value.trim(),
        name: document.getElementById("prodNameInput").value.trim(),
        category: document.getElementById("prodCategoryInput").value.trim(),
        quantity: Number(document.getElementById("prodQtyInput").value),
        price: Number(document.getElementById("prodPriceInput").value),
        supplier: document.getElementById("prodSupplierInput").value.trim()
      };

      try {
        const res = await apiPost(mode === "edit" ? "update_product" : "add_product", payload);
        showToast(res.message, "success");
        modal.hide();
        await loadProducts();
        refreshNotifications();
      } catch (err) {
        showToast(err.message, "error");
      }
    });

    document.getElementById("confirmDeleteProdBtn").addEventListener("click", async () => {
      const id = document.getElementById("deleteProdId").value;
      try {
        const res = await apiPost("delete_product", { id });
        showToast(res.message, "success");
        deleteModal.hide();
        await loadProducts();
        refreshNotifications();
      } catch (err) {
        showToast(err.message, "error");
      }
    });

    let debounce;
    searchInput.addEventListener("input", () => {
      clearTimeout(debounce);
      debounce = setTimeout(loadProducts, 220);
    });
    categorySelect.addEventListener("change", loadProducts);

    await loadProducts();
  }

  /* ---------------- Page 4: Stock Management ---------------- */

  async function initStockPage() {
    const stockBody = document.getElementById("stockTableBody");
    const logBody = document.getElementById("stockLogsBody");
    const modalEl = document.getElementById("stockAdjustModal");
    const modal = bootstrap.Modal.getOrCreateInstance(modalEl);

    async function loadStockData() {
      try {
        const [prodRes, lowRes, logRes] = await Promise.all([
          apiGet("products"),
          apiGet("low_stock"),
          apiGet("stock_logs", { limit: 40 })
        ]);

        const minLevel = prodRes.min_stock_level;
        document.getElementById("minStockDisplay").textContent = `${minLevel} units`;
        document.getElementById("lowStockAlertCount").textContent = lowRes.count;

        const lowBanner = document.getElementById("lowStockBannerList");
        const lows = lowRes.products || [];
        lowBanner.innerHTML = lows.length
          ? lows.map((p) => `
            <div class="d-flex align-items-center justify-content-between p-2 px-3 bg-white border rounded-3 mb-2">
              <div>
                <span class="fw-bold">${escapeHtml(p.name)}</span>
                <span class="text-muted small ms-2">(${escapeHtml(p.id)})</span>
              </div>
              <div class="d-flex align-items-center gap-3">
                <span class="fw-bold ${p.quantity === 0 ? "text-danger" : "text-warning"}">${p.quantity} in stock</span>
                <button type="button" class="btn btn-sm btn-primary-navy stock-op-btn" data-op="add_stock" data-id="${escapeHtml(p.id)}" data-name="${escapeHtml(p.name)}" data-qty="${p.quantity}">+ Restock</button>
              </div>
            </div>`).join("")
          : `<div class="text-success fw-medium small">No low-stock alerts. All products meet minimum stock level.</div>`;

        const items = prodRes.products || [];
        stockBody.innerHTML = items.map((p) => `
          <tr>
            <td class="fw-bold text-primary">${escapeHtml(p.id)}</td>
            <td class="fw-semibold">${escapeHtml(p.name)}</td>
            <td>${escapeHtml(p.category)}</td>
            <td class="fs-6 fw-bold">${p.quantity}</td>
            <td>${minLevel}</td>
            <td>${statusBadge(p.status)}</td>
            <td class="text-end text-nowrap">
              <button type="button" class="btn btn-sm btn-outline-success me-1 stock-op-btn" data-op="add_stock" data-id="${escapeHtml(p.id)}" data-name="${escapeHtml(p.name)}" data-qty="${p.quantity}">+ Add Stock</button>
              <button type="button" class="btn btn-sm btn-outline-warning stock-op-btn" data-op="reduce_stock" data-id="${escapeHtml(p.id)}" data-name="${escapeHtml(p.name)}" data-qty="${p.quantity}" ${p.quantity === 0 ? "disabled" : ""}>- Reduce Stock</button>
            </td>
          </tr>`).join("");

        document.querySelectorAll(".stock-op-btn").forEach((btn) => {
          btn.addEventListener("click", () => {
            openAdjustModal(btn.dataset.op, btn.dataset.id, btn.dataset.name, btn.dataset.qty);
          });
        });

        const logs = logRes.logs || [];
        logBody.innerHTML = logs.length
          ? logs.map((l) => {
            const cls = l.delta >= 0 ? "badge-action-add" : "badge-action-reduce";
            const sign = l.delta > 0 ? `+${l.delta}` : `${l.delta}`;
            return `
              <tr>
                <td class="text-muted small">${escapeHtml(l.timestamp)}</td>
                <td class="fw-semibold">${escapeHtml(l.product_name)} <span class="text-muted small">(${escapeHtml(l.product_id)})</span></td>
                <td><span class="status-badge ${cls}">${escapeHtml(l.action)} (${sign})</span></td>
                <td>${l.qty_before} &rarr; <strong>${l.qty_after}</strong></td>
                <td class="small">${escapeHtml(l.note)}</td>
                <td class="small text-muted">${escapeHtml(l.actor)}</td>
              </tr>`;
          }).join("")
          : `<tr><td colspan="6" class="text-center text-muted py-4">No stock movement logs yet.</td></tr>`;

        const restockId = new URLSearchParams(window.location.search).get("restock");
        if (restockId) {
          const target = items.find((x) => x.id === restockId);
          if (target) {
            openAdjustModal("add_stock", target.id, target.name, target.quantity);
            window.history.replaceState({}, "", "stock.html");
          }
        }
      } catch (err) {
        showToast(err.message, "error");
      }
    }

    function openAdjustModal(op, id, name, currentQty) {
      const isAdd = op === "add_stock";
      document.getElementById("stockModalTitle").textContent = isAdd ? "Add Stock Quantity" : "Reduce Stock Quantity";
      document.getElementById("stockOpType").value = op;
      document.getElementById("stockProdId").value = id;
      document.getElementById("stockProdInfo").textContent = `${name} (${id}) — Current Stock: ${currentQty}`;
      document.getElementById("stockAmountInput").value = "";
      document.getElementById("stockNoteInput").value = "";
      modal.show();
    }

    document.getElementById("stockAdjustForm").addEventListener("submit", async (e) => {
      e.preventDefault();
      const op = document.getElementById("stockOpType").value;
      const payload = {
        id: document.getElementById("stockProdId").value,
        amount: Number(document.getElementById("stockAmountInput").value),
        note: document.getElementById("stockNoteInput").value.trim()
      };
      try {
        const res = await apiPost(op, payload);
        showToast(res.message, "success");
        modal.hide();
        await loadStockData();
        refreshNotifications();
      } catch (err) {
        showToast(err.message, "error");
      }
    });

    await loadStockData();
  }

  /* ---------------- Page 5: Sales & Billing ---------------- */

  async function initSalesPage() {
    let productsCache = [];
    const prodSelect = document.getElementById("saleProductSelect");
    const qtyInput = document.getElementById("saleQtyInput");
    const customerInput = document.getElementById("saleCustomerInput");
    const submitBtn = document.getElementById("completeSaleBtn");
    const stockWarn = document.getElementById("saleStockWarning");
    const salesBody = document.getElementById("salesHistoryBody");

    function updateTotalsPreview() {
      const pid = prodSelect.value;
      const p = productsCache.find((x) => x.id === pid);
      const qty = parseInt(qtyInput.value || "0", 10);

      if (!p) {
        document.getElementById("saleUnitPrice").textContent = formatMoney(0);
        document.getElementById("saleAvailStock").textContent = "0";
        document.getElementById("saleSubtotal").textContent = formatMoney(0);
        document.getElementById("saleTax").textContent = formatMoney(0);
        document.getElementById("saleGrandTotal").textContent = formatMoney(0);
        submitBtn.disabled = true;
        return;
      }

      document.getElementById("saleUnitPrice").textContent = formatMoney(p.price);
      document.getElementById("saleAvailStock").textContent = `${p.quantity} units`;

      const validQty = Number.isInteger(qty) && qty > 0;
      const subtotal = validQty ? p.price * qty : 0;
      const taxRate = Number(state.settings.tax_rate || 0);
      const tax = subtotal * (taxRate / 100);
      const total = subtotal + tax;

      document.getElementById("saleTaxLabel").textContent = `Tax (${taxRate.toFixed(2)}%):`;
      document.getElementById("saleSubtotal").textContent = formatMoney(subtotal);
      document.getElementById("saleTax").textContent = formatMoney(tax);
      document.getElementById("saleGrandTotal").textContent = formatMoney(total);

      if (qty > p.quantity) {
        stockWarn.textContent = `Insufficient stock! Only ${p.quantity} units available.`;
        stockWarn.classList.remove("d-none");
        submitBtn.disabled = true;
      } else {
        stockWarn.classList.add("d-none");
        submitBtn.disabled = !validQty || p.quantity <= 0;
      }
    }

    async function loadSalesPageData() {
      try {
        const [prodRes, salesRes] = await Promise.all([
          apiGet("products"),
          apiGet("sales_list", { limit: 100 })
        ]);

        productsCache = prodRes.products || [];
        const prevVal = prodSelect.value;
        prodSelect.innerHTML = `<option value="">-- Choose a Product --</option>` +
          productsCache.map((p) =>
            `<option value="${escapeHtml(p.id)}" ${p.quantity === 0 ? "disabled" : ""}>
              ${escapeHtml(p.name)} (${escapeHtml(p.id)}) — ${formatMoney(p.price)} [${p.quantity} in stock]
            </option>`
          ).join("");
        if (prevVal) prodSelect.value = prevVal;
        updateTotalsPreview();

        const sales = salesRes.sales || [];
        salesBody.innerHTML = sales.length
          ? sales.map((s) => `
            <tr>
              <td class="fw-bold text-primary">${escapeHtml(s.invoice_no)}</td>
              <td>${escapeHtml(s.product_name)} <span class="text-muted small">(${escapeHtml(s.product_id)})</span></td>
              <td>${escapeHtml(s.customer_name)}</td>
              <td>${s.quantity}</td>
              <td>${formatMoney(s.unit_price)}</td>
              <td class="fw-bold">${formatMoney(s.total_price)}</td>
              <td class="text-muted small">${escapeHtml(s.timestamp)}</td>
              <td class="text-end">
                <button type="button" class="btn btn-sm btn-outline-primary view-sale-inv-btn" data-sale-id="${s.sale_id}">Invoice</button>
              </td>
            </tr>`).join("")
          : `<tr><td colspan="8" class="text-center text-muted py-4">No sales transactions recorded yet.</td></tr>`;

        salesBody.querySelectorAll(".view-sale-inv-btn").forEach((btn) => {
          btn.addEventListener("click", () => openInvoiceModal(btn.dataset.saleId));
        });
      } catch (err) {
        showToast(err.message, "error");
      }
    }

    prodSelect.addEventListener("change", updateTotalsPreview);
    qtyInput.addEventListener("input", updateTotalsPreview);

    document.getElementById("salesForm").addEventListener("submit", async (e) => {
      e.preventDefault();
      submitBtn.disabled = true;
      try {
        const res = await apiPost("sell_product", {
          product_id: prodSelect.value,
          quantity: parseInt(qtyInput.value, 10),
          customer_name: customerInput.value.trim() || "Walk-in Customer"
        });
        showToast(res.message, "success");
        qtyInput.value = "1";
        customerInput.value = "";
        await loadSalesPageData();
        refreshNotifications();
        if (res.sale?.sale_id) {
          await openInvoiceModal(res.sale.sale_id);
        }
      } catch (err) {
        showToast(err.message, "error");
      } finally {
        updateTotalsPreview();
      }
    });

    await loadSalesPageData();
  }

  /* ---------------- Page 6: Reports & Analytics ---------------- */

  async function initReportsPage() {
    const dateInput = document.getElementById("reportDateFilter");
    const monthInput = document.getElementById("reportMonthFilter");
    let lastReportData = null;

    async function loadReports() {
      const params = {};
      if (dateInput.value) params.date = dateInput.value;
      if (monthInput.value) params.month = monthInput.value;

      try {
        const data = await apiGet("reports", params);
        lastReportData = data;
        const rev = data.revenue_report;

        /* 1. Revenue Report KPIs */
        document.getElementById("repGrossSub").textContent = formatMoney(rev.subtotal_revenue);
        document.getElementById("repTaxTotal").textContent = formatMoney(rev.total_tax);
        document.getElementById("repNetRevenue").textContent = formatMoney(rev.total_revenue);
        document.getElementById("repAvgOrder").textContent = formatMoney(rev.avg_order_value);
        document.getElementById("repTxCount").textContent = rev.total_transactions;
        document.getElementById("repInvValuation").textContent = formatMoney(rev.inventory_valuation);

        /* 2. Daily Sales Report */
        const dailyTx = data.daily_filtered?.transactions || [];
        document.getElementById("dailyFilterSummary").textContent =
          `${data.daily_filtered.transactions_count} orders · ${data.daily_filtered.units_sold} units · ${formatMoney(data.daily_filtered.total_revenue)}`;
        document.getElementById("dailySalesTableBody").innerHTML = dailyTx.length
          ? dailyTx.map((s) => `
            <tr>
              <td><button type="button" class="btn btn-link btn-sm p-0 fw-semibold rep-inv-btn" data-sale-id="${s.sale_id}">${escapeHtml(s.invoice_no)}</button></td>
              <td>${escapeHtml(s.product_name)}</td>
              <td>${escapeHtml(s.customer_name)}</td>
              <td>${s.quantity}</td>
              <td class="fw-semibold">${formatMoney(s.total_price)}</td>
              <td class="small text-muted">${escapeHtml(s.timestamp)}</td>
            </tr>`).join("")
          : `<tr><td colspan="6" class="text-center text-muted py-3">No sales for selected date filter.</td></tr>`;

        /* 3. Monthly Sales Report */
        const monthlyTx = data.monthly_filtered?.transactions || [];
        document.getElementById("monthlyFilterSummary").textContent =
          `${data.monthly_filtered.transactions_count} orders · ${data.monthly_filtered.units_sold} units · ${formatMoney(data.monthly_filtered.total_revenue)}`;
        document.getElementById("monthlySalesTableBody").innerHTML = monthlyTx.length
          ? monthlyTx.map((s) => `
            <tr>
              <td><button type="button" class="btn btn-link btn-sm p-0 fw-semibold rep-inv-btn" data-sale-id="${s.sale_id}">${escapeHtml(s.invoice_no)}</button></td>
              <td>${escapeHtml(s.product_name)}</td>
              <td>${escapeHtml(s.customer_name)}</td>
              <td>${s.quantity}</td>
              <td class="fw-semibold">${formatMoney(s.total_price)}</td>
              <td class="small text-muted">${escapeHtml(s.month)}</td>
            </tr>`).join("")
          : `<tr><td colspan="6" class="text-center text-muted py-3">No sales for selected month filter.</td></tr>`;

        /* 4. Product-wise Sales */
        const pwise = data.product_wise_sales || [];
        document.getElementById("productWiseTableBody").innerHTML = pwise.map((p) => `
          <tr>
            <td class="fw-semibold">${escapeHtml(p.product_id)}</td>
            <td>${escapeHtml(p.product_name)}</td>
            <td>${escapeHtml(p.category)}</td>
            <td>${p.transactions}</td>
            <td class="fw-bold">${p.units_sold}</td>
            <td class="fw-bold text-primary">${formatMoney(p.revenue)}</td>
            <td>${p.current_stock}</td>
          </tr>`).join("");

        /* 5. Low-Stock Report */
        const lows = data.low_stock_report || [];
        document.getElementById("lowStockReportBody").innerHTML = lows.length
          ? lows.map((p) => `
            <tr>
              <td class="fw-semibold">${escapeHtml(p.id)}</td>
              <td>${escapeHtml(p.name)}</td>
              <td>${escapeHtml(p.supplier)}</td>
              <td class="fw-bold text-danger">${p.quantity}</td>
              <td>${data.min_stock_level}</td>
              <td>${statusBadge(p.status)}</td>
            </tr>`).join("")
          : `<tr><td colspan="6" class="text-center text-success py-3">No low-stock products detected.</td></tr>`;

        /* 6. Best-Selling Report */
        const best = data.best_selling_products || [];
        document.getElementById("bestSellingTableBody").innerHTML = best.length
          ? best.map((p, idx) => `
            <tr>
              <td><span class="badge bg-primary rounded-pill">#${idx + 1}</span></td>
              <td class="fw-semibold">${escapeHtml(p.product_name)}</td>
              <td>${escapeHtml(p.category)}</td>
              <td class="fw-bold">${p.units_sold}</td>
              <td class="fw-bold text-primary">${formatMoney(p.revenue)}</td>
            </tr>`).join("")
          : `<tr><td colspan="5" class="text-center text-muted py-3">No sales recorded yet.</td></tr>`;

        document.querySelectorAll(".rep-inv-btn").forEach((b) => {
          b.addEventListener("click", () => openInvoiceModal(b.dataset.saleId));
        });

        renderReportCharts(data);
      } catch (err) {
        showToast(err.message, "error");
      }
    }

    function renderReportCharts(data) {
      if (typeof Chart === "undefined") return;

      const daily = data.daily_summary || [];
      destroyChart("repDaily");
      state.charts.repDaily = new Chart(document.getElementById("reportDailyChart"), {
        type: "line",
        data: {
          labels: daily.map((d) => d.date),
          datasets: [{
            label: `Daily Revenue (${state.settings.currency})`,
            data: daily.map((d) => d.revenue),
            borderColor: "#2563eb",
            backgroundColor: "rgba(37, 99, 235, 0.14)",
            fill: true,
            tension: 0.3
          }]
        },
        options: { responsive: true, maintainAspectRatio: false }
      });

      const monthly = data.monthly_summary || [];
      destroyChart("repMonthly");
      state.charts.repMonthly = new Chart(document.getElementById("reportMonthlyChart"), {
        type: "bar",
        data: {
          labels: monthly.map((m) => m.month),
          datasets: [{
            label: `Monthly Revenue (${state.settings.currency})`,
            data: monthly.map((m) => m.revenue),
            backgroundColor: "#0f172a",
            borderRadius: 8
          }]
        },
        options: { responsive: true, maintainAspectRatio: false }
      });
    }

    document.getElementById("applyReportFiltersBtn").addEventListener("click", loadReports);
    document.getElementById("clearReportFiltersBtn").addEventListener("click", () => {
      dateInput.value = "";
      monthInput.value = "";
      loadReports();
    });

    document.getElementById("exportCsvBtn").addEventListener("click", () => {
      if (!lastReportData) return;
      const rows = [["Product ID", "Product Name", "Category", "Transactions", "Units Sold", "Revenue", "Current Stock"]];
      (lastReportData.product_wise_sales || []).forEach((p) => {
        rows.push([p.product_id, p.product_name, p.category, p.transactions, p.units_sold, p.revenue.toFixed(2), p.current_stock]);
      });
      const csv = rows.map((r) => r.map((v) => `"${String(v).replace(/"/g, '""')}"`).join(",")).join("\n");
      const blob = new Blob([csv], { type: "text/csv;charset=utf-8;" });
      const url = URL.createObjectURL(blob);
      const a = document.createElement("a");
      a.href = url;
      a.download = "inventory_sales_report.csv";
      a.click();
      URL.revokeObjectURL(url);
    });

    document.getElementById("printReportBtn").addEventListener("click", () => window.print());

    await loadReports();
  }

  /* ---------------- Page 7: Settings ---------------- */

  async function initSettingsPage() {
    try {
      const data = await apiGet("get_settings");
      const st = data.settings;
      document.getElementById("settingCompanyInput").value = st.company_name;
      document.getElementById("settingMinStockInput").value = st.min_stock_level;
      document.getElementById("settingTaxRateInput").value = st.tax_rate;
      document.getElementById("settingCurrencyInput").value = st.currency;

      document.getElementById("statProductsCount").textContent = data.stats.products_count;
      document.getElementById("statSalesCount").textContent = data.stats.sales_count;
      document.getElementById("statLogsCount").textContent = data.stats.logs_count;
    } catch (err) {
      showToast(err.message, "error");
    }

    document.getElementById("settingsForm").addEventListener("submit", async (e) => {
      e.preventDefault();
      try {
        const res = await apiPost("save_settings", {
          company_name: document.getElementById("settingCompanyInput").value.trim(),
          min_stock_level: Number(document.getElementById("settingMinStockInput").value),
          tax_rate: Number(document.getElementById("settingTaxRateInput").value),
          currency: document.getElementById("settingCurrencyInput").value.trim()
        });
        showToast(res.message, "success");
        refreshNotifications();
      } catch (err) {
        showToast(err.message, "error");
      }
    });

    document.getElementById("passwordForm").addEventListener("submit", async (e) => {
      e.preventDefault();
      const cur = document.getElementById("currentPwInput").value;
      const npw = document.getElementById("newPwInput").value;
      const cpw = document.getElementById("confirmPwInput").value;

      if (npw !== cpw) {
        showToast("New password and confirmation do not match", "error");
        return;
      }

      try {
        const res = await apiPost("change_password", {
          current_password: cur,
          new_password: npw
        });
        showToast(res.message, "success");
        e.target.reset();
      } catch (err) {
        showToast(err.message, "error");
      }
    });
  }

  /* ---------------- Bootstrap ---------------- */

  async function initApp() {
    const page = document.body.dataset.page;
    const title = document.body.dataset.title || "Smart Inventory Management System";

    if (page === "login") {
      await initLoginPage();
      return;
    }

    try {
      const session = await apiGet("session_status");
      if (!session.authenticated) {
        window.location.href = "index.html";
        return;
      }
      state.user = session.user;
      state.csrfToken = session.csrf_token || "";
      if (session.settings) {
        state.settings = { ...state.settings, ...session.settings };
      }
    } catch (_) {
      window.location.href = "index.html";
      return;
    }

    renderShell(page, title);
    refreshNotifications();

    switch (page) {
      case "dashboard": await initDashboardPage(); break;
      case "products":  await initProductsPage(); break;
      case "stock":     await initStockPage(); break;
      case "sales":     await initSalesPage(); break;
      case "reports":   await initReportsPage(); break;
      case "settings":  await initSettingsPage(); break;
      default: break;
    }
  }

  document.addEventListener("DOMContentLoaded", initApp);
})();
