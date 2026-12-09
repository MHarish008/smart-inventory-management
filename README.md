# SMART INVENTORY MANAGEMENT SYSTEM

A full-stack, capstone-ready **Smart Inventory Management System** built with a modern responsive web dashboard (**HTML5, CSS3, JavaScript, Bootstrap 5, Chart.js**) and a **100% C backend** communicating via **CGI (Common Gateway Interface)** with persistent binary file storage (`products.dat`, `sales.dat`).

---

## 1. Key Features

- **Dashboard**: Live KPIs (Total Products, Total Stock Quantity, Total Sales, Total Revenue, Low Stock Products), interactive Chart.js charts (Monthly Sales Analysis, Product Stock Overview, Best-Selling Products), Low Stock Watchlist, and Recent Transactions.
- **Product Management**: Add, view, update, delete, and search products by ID/name/category/supplier with strict backend validation and duplicate ID prevention.
- **Stock Management**: Add stock, reduce stock, configurable minimum stock threshold, automatic low-stock notifications, negative-stock prevention, and full stock adjustment audit log (`stock_log.dat`).
- **Sales & Billing**: Live price/tax calculation, automatic stock deduction, overselling prevention, permanent sales history (`sales.dat`), and printable/HTML-escaped invoices (`generateInvoice()`).
- **Reports & Analytics**: Daily Sales, Monthly Sales, Total Revenue, Product-Wise Sales, Low-Stock, and Best-Selling Products reports with Chart.js visualizations and CSV export.
- **Security & Concurrency**:
  - Administrator authentication (`admin` / `Admin@123` default)
  - Pure-C **PBKDF2-HMAC-SHA256** salted password hashing
  - `HttpOnly; SameSite=Strict` session cookies + `X-CSRF-Token` verification
  - Cross-process exclusive file locking (`LockFileEx` on Windows, `flock` on POSIX) + atomic temp-file replacement
  - Strict `data/` directory allowlisting (prevents path traversal) & HTML/JSON output escaping

---

## 2. Project Folder Structure

```text
smart-inventory/
├── frontend/
│   ├── index.html          # Administrator Login
│   ├── dashboard.html      # Analytics Dashboard
│   ├── products.html       # Product CRUD & Search
│   ├── stock.html          # Stock Adjustments & Alerts
│   ├── sales.html          # POS Billing & Invoices
│   ├── reports.html        # 6 Analytical Reports & CSV Export
│   ├── settings.html       # Thresholds, Tax & Password Settings
│   ├── css/style.css       # Dark Navy / White / Blue Theme
│   ├── js/app.js           # Frontend Logic & Chart.js Integration
│   └── assets/logo.svg     # Vector Brand Logo
├── backend/
│   ├── main.c              # CGI Router & CLI Seeder
│   ├── product.c / .h      # addProduct, viewProducts, searchProduct, updateProduct, deleteProduct
│   ├── stock.c / .h        # addStock, reduceStock, getLowStockProducts
│   ├── sales.c / .h        # sellProduct, generateInvoice
│   ├── reports.c / .h      # generateSalesReport, calculateRevenue
│   ├── storage.c / .h      # Binary File I/O, Locking & Path Safety
│   ├── auth.c / .h         # PBKDF2-SHA256 Auth, Sessions & CSRF
│   ├── cgi_utils.c / .h    # CGI Request Parser, Validation & Escaping
│   └── server.c            # Standalone Pure-C HTTP + CGI Dev Server
├── data/
│   ├── products.dat        # Persistent Product Records
│   └── sales.dat           # Persistent Sales Records
├── Dockerfile              # Multi-stage GCC Build + Debian Runtime
├── .dockerignore
├── .gitignore
├── render.yaml             # Render Blueprint (Docker + Persistent Disk)
├── Makefile
└── README.md
```

---

## 3. REST API & CGI Routes

`server.c` listens on `0.0.0.0:$PORT` (default `10000`), serves static files from `frontend/`, and routes REST + CGI requests to the compiled C backend:

| Method | Route | Description |
|---|---|---|
| `GET` | `/health` | Health check (`{"status":"ok"}`) |
| `POST` | `/api/auth/login` | Admin login (cookie + CSRF token) |
| `POST` | `/api/auth/logout` | Destroy session |
| `GET` | `/api/auth/session` | Check active session |
| `POST` | `/api/auth/password` | Change admin password |
| `GET` | `/api/dashboard` | KPIs, charts, recent sales, low stock |
| `GET` | `/api/products` | List/filter/search products (`?q=...&category=...`) |
| `POST` | `/api/products` | `addProduct()` |
| `PUT` | `/api/products` | `updateProduct()` |
| `DELETE` | `/api/products` | `deleteProduct()` |
| `POST` | `/api/stock/add` | `addStock()` |
| `POST` | `/api/stock/reduce` | `reduceStock()` |
| `GET` | `/api/stock/low` | `getLowStockProducts()` |
| `GET` | `/api/stock/logs` | Stock adjustment history |
| `POST` | `/api/sales` | `sellProduct()` |
| `GET` | `/api/sales` | List sales transactions |
| `GET` | `/api/invoices` | `generateInvoice()` (JSON or `?format=html`) |
| `GET` | `/api/reports` | `generateSalesReport()` |
| `GET` | `/api/revenue` | `calculateRevenue()` |
| `GET` / `PUT` | `/api/settings` | Read/save min stock level, tax rate, currency |
| `*` | `/cgi-bin/inventory.cgi` | Direct CGI endpoint (`?action=...`) |

*(Optional `CORS_ORIGIN` environment variable enables credentialed CORS for a specific external frontend origin.)*

---

## 4. Local Compilation & Quick Start

### Prerequisites
- **GCC** or **Clang** (C11 compiler)
  - **Windows**: Install [WinLibs MinGW-w64](https://winlibs.com/) or MSYS2 (`pacman -S mingw-w64-ucrt-x86_64-gcc make`) and add `bin` to `PATH`.
  - **Linux (Ubuntu/Debian)**: `sudo apt install build-essential`
  - **macOS**: `xcode-select --install`

### Build & Run (Built-in C CGI Server)

From inside `smart-inventory/`:

```bash
# 1. Compile the C CGI binary (cgi-bin/inventory.cgi) and C CGI server (inventory_server)
make all

# 2. Populate sample initial products and historical sales in data/
make seed

# 3. Start the C HTTP+CGI server on http://127.0.0.1:8080
make run
```

If `make` is not installed on Windows, compile directly with `gcc`:

```powershell
mkdir cgi-bin -Force
gcc -Wall -Wextra -std=c11 -O2 backend/main.c backend/storage.c backend/cgi_utils.c backend/auth.c backend/product.c backend/stock.c backend/sales.c backend/reports.c -o cgi-bin/inventory.cgi -ladvapi32
gcc -Wall -Wextra -std=c11 -O2 backend/server.c -o inventory_server.exe -lws2_32
.\cgi-bin\inventory.cgi --seed
.\inventory_server.exe 8080
```

Then open **http://127.0.0.1:8080** in your browser and sign in with:
- **Username**: `admin`
- **Password**: `Admin@123`

---

## 5. Docker Local Run & Render Cloud Deployment

### Local Docker Test

```bash
docker build -t smart-inventory .
docker run --rm -p 10000:10000 -e PORT=10000 -e INVENTORY_DATA_DIR=/var/data -v smart_inventory_data:/var/data smart-inventory
```

### Step-by-Step Deployment on Render

1. **Upload the project to GitHub**
   - Create a new GitHub repository (e.g., `smart-inventory`).
   - Initialize Git inside `smart-inventory/` and push all files (`frontend/`, `backend/`, `data/`, `Dockerfile`, `.dockerignore`, `.gitignore`, `render.yaml`, `Makefile`, `README.md`):
     ```bash
     cd smart-inventory
     git init
     git add .
     git commit -m "Initial commit: Smart Inventory Management System (C + Docker)"
     git branch -M main
     git remote add origin https://github.com/<your-username>/smart-inventory.git
     git push -u origin main
     ```
2. **Connect GitHub to Render**
   - Sign in to [Render](https://dashboard.render.com/) and connect your GitHub account under **Account Settings -> GitHub**.
3. **Create a new Web Service**
   - Click **New + -> Blueprint** (to auto-load `render.yaml`) OR **New + -> Web Service** and select your `smart-inventory` repository.
4. **Select Docker as the runtime**
   - Ensure **Runtime** is set to **Docker** and **Dockerfile Path** is `./Dockerfile`.
   - Set **Health Check Path** to `/health`.
5. **Configure persistent storage**
   - Under **Disks**, attach a Persistent Disk:
     - **Name:** `smart-inventory-data`
     - **Mount Path:** `/var/data`
     - **Size:** `1 GB`
   - Under **Environment Variables**, set:
     - `INVENTORY_DATA_DIR` = `/var/data`
     - *(Render automatically injects `PORT`; the C server binds `0.0.0.0:$PORT`.)*
6. **Deploy the application**
   - Click **Create Web Service** / **Apply**. Render builds the Docker image using GCC, runs `inventory.cgi --seed` to initialize `/var/data` if empty, and starts `./inventory_server`.
7. **Obtain the public HTTPS URL**
   - Once the service shows **Live** and `/health` passes, copy your public HTTPS URL (e.g., `https://smart-inventory-system.onrender.com`).
8. **Test using the deployed URL**
   - Verify health check: `curl https://<your-app>.onrender.com/health` -> `{"success":true,"status":"ok",...}`
   - Open `https://<your-app>.onrender.com` in your browser, log in (`admin` / `Admin@123`), add/update/delete a product, adjust stock, complete a sale and inspect the generated invoice, check Reports, and confirm records persist across a **Manual Restart** in Render.

---

## 6. Production Web Server CGI Setup (Apache / Nginx / IIS)

### Option A: Apache HTTP Server (`mod_cgi`)

1. Enable `mod_cgi` (Linux: `sudo a2enmod cgi && sudo systemctl restart apache2`).
2. Compile the CGI binary: `make cgi`.
3. Add a VirtualHost pointing `/` to `frontend/` and `/cgi-bin/` to `cgi-bin/`:

```apache
<VirtualHost *:80>
    ServerName smart-inventory.local
    DocumentRoot "/path/to/smart-inventory/frontend"

    <Directory "/path/to/smart-inventory/frontend">
        Options Indexes FollowSymLinks
        AllowOverride None
        Require all granted
    </Directory>

    ScriptAlias /cgi-bin/ "/path/to/smart-inventory/cgi-bin/"
    <Directory "/path/to/smart-inventory/cgi-bin">
        AllowOverride None
        Options +ExecCGI
        Require all granted
    </Directory>
</VirtualHost>
```
Ensure the Apache user (e.g., `www-data`) has read/write permissions on `/path/to/smart-inventory/data`.

### Option B: Nginx + `fcgiwrap` (Linux)

```nginx
server {
    listen 80;
    server_name smart-inventory.local;
    root /path/to/smart-inventory/frontend;
    index index.html;

    location /cgi-bin/ {
        gzip off;
        include fastcgi_params;
        fastcgi_param SCRIPT_FILENAME /path/to/smart-inventory$fastcgi_script_name;
        fastcgi_pass unix:/var/run/fcgiwrap.socket;
    }
}
```

### Option C: Windows IIS

1. Enable **CGI** role feature in Windows Features (*Internet Information Services -> World Wide Web Services -> Application Development Features -> CGI*).
2. Create a site pointing to `smart-inventory\frontend` and a virtual directory `/cgi-bin` pointing to `smart-inventory\cgi-bin`.
3. In **Handler Mappings**, add a `CgiModule` mapping for `*.cgi` -> `...\cgi-bin\inventory.cgi`, and allow it in **ISAPI and CGI Restrictions**.

---

## 7. Testing Instructions & Sample Test Cases

### A. Automated / CLI CGI Smoke Tests

With `inventory_server` running on port `8080`:

1. **Test Unauthenticated Protection (Expected: HTTP 401)**
   ```bash
   curl -i "http://127.0.0.1:8080/cgi-bin/inventory.cgi?action=dashboard"
   ```
   Expected: `HTTP/1.1 401 Unauthorized` and `{"success":false,"error":"Authentication required. Please log in."}`.

2. **Test Administrator Login (Expected: HTTP 200 + Session Cookie + CSRF Token)**
   ```bash
   curl -i -c cookies.txt -X POST "http://127.0.0.1:8080/cgi-bin/inventory.cgi?action=login" ^
     -H "Content-Type: application/json" ^
     -d "{\"username\":\"admin\",\"password\":\"Admin@123\"}"
   ```
   Expected: `{"success":true,"message":"Login successful","user":{"username":"admin","role":"ADMIN"},"csrf_token":"..."}`.

3. **Test Adding a Product & Duplicate ID Rejection**
   - Input: `id=PRD-2001`, `name=USB-C Hub`, `category=Accessories`, `quantity=25`, `price=45.00`, `supplier=Anker Direct`
   - Expected: `{"success":true,"message":"Product added successfully"}`.
   - Repeat with `id=PRD-2001`: Expected HTTP `400` with `"Duplicate Product ID 'PRD-2001' already exists"`.

4. **Test Negative Stock & Overselling Prevention**
   - Attempt `reduce_stock` with `id=PRD-2001`, `amount=100` -> Expected HTTP `400`: `"Insufficient stock: available 25, cannot reduce by 100"`.
   - Attempt `sell_product` with `product_id=PRD-2001`, `quantity=999` -> Expected HTTP `400`: `"Insufficient stock for 'USB-C Hub': available 25, requested 999"`.

5. **Test Valid Sale & Automatic Stock Deduction**
   - Input: `sell_product` with `product_id=PRD-2001`, `quantity=5`, `customer_name=Test Client`
   - Expected: HTTP `200`, generates `INV-YYYY-XXXX` with `subtotal: 225.00`, `tax_amount: 11.25` (at 5% tax), `total_price: 236.25`, and `PRD-2001` stock drops from `25` to `20`.

6. **Test Data Persistence Across Restarts**
   - Stop `inventory_server`, restart it, and refresh the Dashboard -> `PRD-2001` (qty `20`) and the generated invoice remain intact in `data/products.dat` and `data/sales.dat`.

### B. UI Verification Checklist
- [ ] Login rejects invalid credentials and grants access with `admin` / `Admin@123`.
- [ ] Dashboard KPIs and 3 Chart.js charts reflect real `products.dat` and `sales.dat` records.
- [ ] Topbar search filters products; Notification bell lists low-stock items (`<= 10` units).
- [ ] Products page supports Add, Search, Category Filter, Edit, and Delete.
- [ ] Stock page supports `+ Add Stock`, `- Reduce Stock`, and logs movements.
- [ ] Sales page calculates totals live, blocks overselling, creates invoices, and prints HTML invoices.
- [ ] Reports page displays Daily, Monthly, Revenue, Product-Wise, Low-Stock, Best-Selling reports, and exports CSV.
- [ ] Settings page updates minimum stock threshold, tax rate, and administrator password.
- [ ] Logout terminates session and redirects to `index.html`.
