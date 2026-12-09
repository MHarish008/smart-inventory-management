#define _CRT_SECURE_NO_WARNINGS
#include "auth.h"

#include <ctype.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#ifdef _WIN32
#include <windows.h>
#include <wincrypt.h>
#endif

#define PBKDF2_ITERATIONS 10000U
#define SALT_BYTES        16
#define HASH_BYTES        32

/* ---------------- Pure C SHA-256 & HMAC-SHA256 ---------------- */

typedef struct {
    uint32_t state[8];
    uint64_t bitlen;
    uint8_t data[64];
    size_t datalen;
} Sha256Ctx;

static const uint32_t SHA256_K[64] = {
    0x428a2f98U, 0x71374491U, 0xb5c0fbcfU, 0xe9b5dba5U, 0x3956c25bU, 0x59f111f1U, 0x923f82a4U, 0xab1c5ed5U,
    0xd807aa98U, 0x12835b01U, 0x243185beU, 0x550c7dc3U, 0x72be5d74U, 0x80deb1feU, 0x9bdc06a7U, 0xc19bf174U,
    0xe49b69c1U, 0xefbe4786U, 0x0fc19dc6U, 0x240ca1ccU, 0x2de92c6fU, 0x4a7484aaU, 0x5cb0a9dcU, 0x76f988daU,
    0x983e5152U, 0xa831c66dU, 0xb00327c8U, 0xbf597fc7U, 0xc6e00bf3U, 0xd5a79147U, 0x06ca6351U, 0x14292967U,
    0x27b70a85U, 0x2e1b2138U, 0x4d2c6dfcU, 0x53380d13U, 0x650a7354U, 0x766a0abbU, 0x81c2c92eU, 0x92722c85U,
    0xa2bfe8a1U, 0xa81a664bU, 0xc24b8b70U, 0xc76c51a3U, 0xd192e819U, 0xd6990624U, 0xf40e3585U, 0x106aa070U,
    0x19a4c116U, 0x1e376c08U, 0x2748774cU, 0x34b0bcb5U, 0x391c0cb3U, 0x4ed8aa4aU, 0x5b9cca4fU, 0x682e6ff3U,
    0x748f82eeU, 0x78a5636fU, 0x84c87814U, 0x8cc70208U, 0x90befffaU, 0xa4506cebU, 0xbef9a3f7U, 0xc67178f2U
};

static uint32_t rotr32(uint32_t x, uint32_t n) {
    return (x >> n) | (x << (32U - n));
}

static void sha256_transform(Sha256Ctx *ctx, const uint8_t data[64]) {
    uint32_t m[64];
    for (int i = 0, j = 0; i < 16; ++i, j += 4) {
        m[i] = ((uint32_t)data[j] << 24) | ((uint32_t)data[j + 1] << 16) |
               ((uint32_t)data[j + 2] << 8) | ((uint32_t)data[j + 3]);
    }
    for (int i = 16; i < 64; ++i) {
        uint32_t s0 = rotr32(m[i - 15], 7) ^ rotr32(m[i - 15], 18) ^ (m[i - 15] >> 3);
        uint32_t s1 = rotr32(m[i - 2], 17) ^ rotr32(m[i - 2], 19) ^ (m[i - 2] >> 10);
        m[i] = m[i - 16] + s0 + m[i - 7] + s1;
    }

    uint32_t a = ctx->state[0], b = ctx->state[1], c = ctx->state[2], d = ctx->state[3];
    uint32_t e = ctx->state[4], f = ctx->state[5], g = ctx->state[6], h = ctx->state[7];

    for (int i = 0; i < 64; ++i) {
        uint32_t S1 = rotr32(e, 6) ^ rotr32(e, 11) ^ rotr32(e, 25);
        uint32_t ch = (e & f) ^ ((~e) & g);
        uint32_t temp1 = h + S1 + ch + SHA256_K[i] + m[i];
        uint32_t S0 = rotr32(a, 2) ^ rotr32(a, 13) ^ rotr32(a, 22);
        uint32_t maj = (a & b) ^ (a & c) ^ (b & c);
        uint32_t temp2 = S0 + maj;

        h = g; g = f; f = e; e = d + temp1;
        d = c; c = b; b = a; a = temp1 + temp2;
    }

    ctx->state[0] += a; ctx->state[1] += b; ctx->state[2] += c; ctx->state[3] += d;
    ctx->state[4] += e; ctx->state[5] += f; ctx->state[6] += g; ctx->state[7] += h;
}

static void sha256_init(Sha256Ctx *ctx) {
    ctx->datalen = 0;
    ctx->bitlen = 0;
    ctx->state[0] = 0x6a09e667U; ctx->state[1] = 0xbb67ae85U;
    ctx->state[2] = 0x3c6ef372U; ctx->state[3] = 0xa54ff53aU;
    ctx->state[4] = 0x510e527fU; ctx->state[5] = 0x9b05688cU;
    ctx->state[6] = 0x1f83d9abU; ctx->state[7] = 0x5be0cd19U;
}

static void sha256_update(Sha256Ctx *ctx, const uint8_t *data, size_t len) {
    for (size_t i = 0; i < len; ++i) {
        ctx->data[ctx->datalen++] = data[i];
        if (ctx->datalen == 64) {
            sha256_transform(ctx, ctx->data);
            ctx->bitlen += 512;
            ctx->datalen = 0;
        }
    }
}

static void sha256_final(Sha256Ctx *ctx, uint8_t hash[32]) {
    size_t i = ctx->datalen;
    if (ctx->datalen < 56) {
        ctx->data[i++] = 0x80;
        while (i < 56) ctx->data[i++] = 0x00;
    } else {
        ctx->data[i++] = 0x80;
        while (i < 64) ctx->data[i++] = 0x00;
        sha256_transform(ctx, ctx->data);
        memset(ctx->data, 0, 56);
    }
    ctx->bitlen += ctx->datalen * 8ULL;
    for (int k = 0; k < 8; ++k) {
        ctx->data[63 - k] = (uint8_t)((ctx->bitlen >> (k * 8)) & 0xFFU);
    }
    sha256_transform(ctx, ctx->data);
    for (int k = 0; k < 8; ++k) {
        hash[k * 4 + 0] = (uint8_t)((ctx->state[k] >> 24) & 0xFFU);
        hash[k * 4 + 1] = (uint8_t)((ctx->state[k] >> 16) & 0xFFU);
        hash[k * 4 + 2] = (uint8_t)((ctx->state[k] >> 8) & 0xFFU);
        hash[k * 4 + 3] = (uint8_t)(ctx->state[k] & 0xFFU);
    }
}

static void hmac_sha256(const uint8_t *key, size_t key_len,
                        const uint8_t *msg, size_t msg_len,
                        uint8_t out[32]) {
    uint8_t k_pad[64];
    uint8_t tk[32];
    if (key_len > 64) {
        Sha256Ctx c;
        sha256_init(&c);
        sha256_update(&c, key, key_len);
        sha256_final(&c, tk);
        key = tk;
        key_len = 32;
    }

    uint8_t i_key_pad[64], o_key_pad[64];
    memset(k_pad, 0, sizeof(k_pad));
    memcpy(k_pad, key, key_len);
    for (int i = 0; i < 64; ++i) {
        i_key_pad[i] = (uint8_t)(k_pad[i] ^ 0x36U);
        o_key_pad[i] = (uint8_t)(k_pad[i] ^ 0x5cU);
    }

    uint8_t inner_hash[32];
    Sha256Ctx c;
    sha256_init(&c);
    sha256_update(&c, i_key_pad, 64);
    sha256_update(&c, msg, msg_len);
    sha256_final(&c, inner_hash);

    sha256_init(&c);
    sha256_update(&c, o_key_pad, 64);
    sha256_update(&c, inner_hash, 32);
    sha256_final(&c, out);
}

static void pbkdf2_hmac_sha256(const char *pw, size_t pw_len,
                               const uint8_t *salt, size_t salt_len,
                               uint32_t iterations, uint8_t out_dk[32]) {
    uint8_t salt_block[64];
    if (salt_len + 4 > sizeof(salt_block)) return;
    memcpy(salt_block, salt, salt_len);
    salt_block[salt_len + 0] = 0;
    salt_block[salt_len + 1] = 0;
    salt_block[salt_len + 2] = 0;
    salt_block[salt_len + 3] = 1;

    uint8_t u[32], t[32];
    hmac_sha256((const uint8_t *)pw, pw_len, salt_block, salt_len + 4, u);
    memcpy(t, u, 32);

    for (uint32_t i = 1; i < iterations; ++i) {
        hmac_sha256((const uint8_t *)pw, pw_len, u, 32, u);
        for (int j = 0; j < 32; ++j) {
            t[j] ^= u[j];
        }
    }
    memcpy(out_dk, t, 32);
}

/* ---------------- CSPRNG & Encoding Helpers ---------------- */

static int get_random_bytes(uint8_t *buf, size_t len) {
#ifdef _WIN32
    HCRYPTPROV hProv = 0;
    if (!CryptAcquireContextA(&hProv, NULL, NULL, PROV_RSA_FULL,
                              CRYPT_VERIFYCONTEXT | CRYPT_SILENT)) {
        return -1;
    }
    BOOL ok = CryptGenRandom(hProv, (DWORD)len, buf);
    CryptReleaseContext(hProv, 0);
    return ok ? 0 : -1;
#else
    FILE *fp = fopen("/dev/urandom", "rb");
    if (!fp) return -1;
    size_t n = fread(buf, 1, len, fp);
    fclose(fp);
    return (n == len) ? 0 : -1;
#endif
}

static void bytes_to_hex(const uint8_t *in, size_t len, char *out) {
    static const char hex[] = "0123456789abcdef";
    for (size_t i = 0; i < len; ++i) {
        out[i * 2]     = hex[(in[i] >> 4) & 0x0F];
        out[i * 2 + 1] = hex[in[i] & 0x0F];
    }
    out[len * 2] = '\0';
}

static int hex_to_bytes(const char *hex, uint8_t *out, size_t out_len) {
    if (!hex || strlen(hex) != out_len * 2) return -1;
    for (size_t i = 0; i < out_len; ++i) {
        unsigned int v = 0;
        for (int k = 0; k < 2; ++k) {
            char c = hex[i * 2 + k];
            int d;
            if (c >= '0' && c <= '9') d = c - '0';
            else if (c >= 'a' && c <= 'f') d = c - 'a' + 10;
            else if (c >= 'A' && c <= 'F') d = c - 'A' + 10;
            else return -1;
            v = (v << 4) | (unsigned int)d;
        }
        out[i] = (uint8_t)v;
    }
    return 0;
}

static int constant_time_eq(const char *a, const char *b) {
    if (!a || !b) return 0;
    size_t la = strlen(a), lb = strlen(b);
    if (la != lb) return 0;
    unsigned char diff = 0;
    for (size_t i = 0; i < la; ++i) {
        diff |= (unsigned char)(a[i] ^ b[i]);
    }
    return diff == 0;
}

/* ---------------- Public Auth API ---------------- */

int auth_hash_password(const char *password, char *out_hash, size_t out_sz) {
    if (!password || !*password || !out_hash || out_sz < 130) return -1;

    uint8_t salt[SALT_BYTES];
    if (get_random_bytes(salt, sizeof(salt)) != 0) return -1;

    uint8_t dk[HASH_BYTES];
    pbkdf2_hmac_sha256(password, strlen(password), salt, sizeof(salt),
                       PBKDF2_ITERATIONS, dk);

    char salt_hex[SALT_BYTES * 2 + 1];
    char dk_hex[HASH_BYTES * 2 + 1];
    bytes_to_hex(salt, sizeof(salt), salt_hex);
    bytes_to_hex(dk, sizeof(dk), dk_hex);

    int n = snprintf(out_hash, out_sz, "pbkdf2_sha256$%u$%s$%s",
                     PBKDF2_ITERATIONS, salt_hex, dk_hex);
    if (n < 0 || (size_t)n >= out_sz) return -1;
    return 0;
}

int auth_verify_password(const char *password, const char *stored_hash) {
    if (!password || !stored_hash) return 0;

    char copy[160];
    snprintf(copy, sizeof(copy), "%s", stored_hash);

    char *alg = copy;
    char *p1 = strchr(alg, '$');
    if (!p1) return 0;
    *p1++ = '\0';

    char *iter_s = p1;
    char *p2 = strchr(iter_s, '$');
    if (!p2) return 0;
    *p2++ = '\0';

    char *salt_hex = p2;
    char *p3 = strchr(salt_hex, '$');
    if (!p3) return 0;
    *p3++ = '\0';

    char *dk_hex_expected = p3;
    if (strcmp(alg, "pbkdf2_sha256") != 0) return 0;

    unsigned long iters = strtoul(iter_s, NULL, 10);
    if (iters < 1000 || iters > 500000) return 0;

    uint8_t salt[SALT_BYTES];
    if (hex_to_bytes(salt_hex, salt, sizeof(salt)) != 0) return 0;

    uint8_t dk[HASH_BYTES];
    pbkdf2_hmac_sha256(password, strlen(password), salt, sizeof(salt),
                       (uint32_t)iters, dk);

    char dk_hex_actual[HASH_BYTES * 2 + 1];
    bytes_to_hex(dk, sizeof(dk), dk_hex_actual);

    return constant_time_eq(dk_hex_actual, dk_hex_expected);
}

int auth_ensure_default_admin(void) {
    if (storage_lock() != 0) return -1;

    UserAccount *users = NULL;
    size_t count = 0;
    if (storage_read_users(&users, &count) != 0) {
        storage_unlock();
        return -1;
    }

    if (count == 0) {
        UserAccount admin;
        memset(&admin, 0, sizeof(admin));
        snprintf(admin.username, sizeof(admin.username), "%s", "admin");
        snprintf(admin.full_name, sizeof(admin.full_name), "%s", "System Administrator");
        snprintf(admin.role, sizeof(admin.role), "%s", "ADMIN");
        if (auth_hash_password("Admin@123", admin.password_hash,
                               sizeof(admin.password_hash)) != 0) {
            free(users);
            storage_unlock();
            return -1;
        }
        admin.created_at = (long long)time(NULL);
        int rc = storage_write_users(&admin, 1);
        free(users);
        storage_unlock();
        return rc;
    }

    free(users);
    storage_unlock();
    return 0;
}

int auth_login(const char *username, const char *password,
               UserSession *out_session, char *err_buf, size_t err_sz) {
    if (!username || !*username || !password || !*password || !out_session) {
        if (err_buf) snprintf(err_buf, err_sz, "Username and password are required");
        return -1;
    }

    if (auth_ensure_default_admin() != 0) {
        if (err_buf) snprintf(err_buf, err_sz, "Unable to initialize user store");
        return -1;
    }

    if (storage_lock() != 0) {
        if (err_buf) snprintf(err_buf, err_sz, "Storage lock error");
        return -1;
    }

    UserAccount *users = NULL;
    size_t ucount = 0;
    if (storage_read_users(&users, &ucount) != 0) {
        storage_unlock();
        if (err_buf) snprintf(err_buf, err_sz, "Unable to read user store");
        return -1;
    }

    int matched_idx = -1;
    for (size_t i = 0; i < ucount; ++i) {
        if (cgi_strcasecmp(users[i].username, username) == 0 &&
            auth_verify_password(password, users[i].password_hash)) {
            matched_idx = (int)i;
            break;
        }
    }

    if (matched_idx < 0) {
        free(users);
        storage_unlock();
        if (err_buf) snprintf(err_buf, err_sz, "Invalid username or password");
        return -1;
    }

    uint8_t tok_raw[32], csrf_raw[32];
    if (get_random_bytes(tok_raw, sizeof(tok_raw)) != 0 ||
        get_random_bytes(csrf_raw, sizeof(csrf_raw)) != 0) {
        free(users);
        storage_unlock();
        if (err_buf) snprintf(err_buf, err_sz, "Failed to generate secure session token");
        return -1;
    }

    long long now = (long long)time(NULL);
    UserSession sess;
    memset(&sess, 0, sizeof(sess));
    bytes_to_hex(tok_raw, sizeof(tok_raw), sess.token);
    bytes_to_hex(csrf_raw, sizeof(csrf_raw), sess.csrf_token);
    snprintf(sess.username, sizeof(sess.username), "%s", users[matched_idx].username);
    snprintf(sess.role, sizeof(sess.role), "%s", users[matched_idx].role);
    sess.created_at = now;
    sess.expires_at = now + SESSION_TTL_SECONDS;
    free(users);

    UserSession *sessions = NULL;
    size_t scount = 0;
    if (storage_read_sessions(&sessions, &scount) != 0) {
        storage_unlock();
        if (err_buf) snprintf(err_buf, err_sz, "Unable to read session store");
        return -1;
    }

    /* Prune expired sessions and cap active sessions */
    UserSession *valid = calloc(scount + 1, sizeof(UserSession));
    if (!valid) {
        free(sessions);
        storage_unlock();
        if (err_buf) snprintf(err_buf, err_sz, "Out of memory");
        return -1;
    }

    size_t vcount = 0;
    for (size_t i = 0; i < scount; ++i) {
        if (sessions[i].expires_at > now) {
            valid[vcount++] = sessions[i];
        }
    }
    valid[vcount++] = sess;

    int rc = storage_write_sessions(valid, vcount);
    free(sessions);
    free(valid);
    storage_unlock();

    if (rc != 0) {
        if (err_buf) snprintf(err_buf, err_sz, "Failed to persist session");
        return -1;
    }

    *out_session = sess;
    return 0;
}

int auth_verify_request(const CgiRequest *req, UserSession *out_session,
                        int require_csrf, char *err_buf, size_t err_sz) {
    char token[128];
    if (cgi_get_cookie(req, SESSION_COOKIE_NAME, token, sizeof(token)) != 0 || !token[0]) {
        if (err_buf) snprintf(err_buf, err_sz, "Authentication required. Please log in.");
        return -1;
    }

    UserSession *sessions = NULL;
    size_t scount = 0;
    if (storage_read_sessions(&sessions, &scount) != 0) {
        if (err_buf) snprintf(err_buf, err_sz, "Session verification failed");
        return -1;
    }

    long long now = (long long)time(NULL);
    int found = 0;
    UserSession matched;
    memset(&matched, 0, sizeof(matched));

    for (size_t i = 0; i < scount; ++i) {
        if (constant_time_eq(sessions[i].token, token)) {
            if (sessions[i].expires_at > now) {
                matched = sessions[i];
                found = 1;
            }
            break;
        }
    }
    free(sessions);

    if (!found) {
        if (err_buf) snprintf(err_buf, err_sz, "Session expired or invalid. Please log in again.");
        return -1;
    }

    if (strcmp(matched.role, "ADMIN") != 0) {
        if (err_buf) snprintf(err_buf, err_sz, "Forbidden: administrator privileges required");
        return -1;
    }

    if (require_csrf) {
        const char *csrf = req->csrf_header[0] ? req->csrf_header : cgi_get_param(req, "_csrf");
        if (!csrf || !constant_time_eq(matched.csrf_token, csrf)) {
            if (err_buf) snprintf(err_buf, err_sz, "Invalid or missing CSRF security token");
            return -1;
        }
    }

    if (out_session) *out_session = matched;
    return 0;
}

int auth_logout(const char *token) {
    if (!token || !*token) return 0;
    if (storage_lock() != 0) return -1;

    UserSession *sessions = NULL;
    size_t scount = 0;
    if (storage_read_sessions(&sessions, &scount) != 0) {
        storage_unlock();
        return -1;
    }

    long long now = (long long)time(NULL);
    UserSession *kept = scount > 0 ? calloc(scount, sizeof(UserSession)) : NULL;
    size_t kcount = 0;

    for (size_t i = 0; i < scount; ++i) {
        if (sessions[i].expires_at > now && !constant_time_eq(sessions[i].token, token)) {
            if (kept) kept[kcount++] = sessions[i];
        }
    }

    int rc = storage_write_sessions(kept, kcount);
    free(sessions);
    free(kept);
    storage_unlock();
    return rc;
}

int auth_change_password(const char *username, const char *current_pw,
                         const char *new_pw, char *err_buf, size_t err_sz) {
    if (!username || !current_pw || !new_pw) {
        if (err_buf) snprintf(err_buf, err_sz, "Missing password parameters");
        return -1;
    }
    if (strlen(new_pw) < 6 || strlen(new_pw) > 72) {
        if (err_buf) snprintf(err_buf, err_sz, "New password must be 6 to 72 characters");
        return -1;
    }

    if (storage_lock() != 0) {
        if (err_buf) snprintf(err_buf, err_sz, "Storage lock error");
        return -1;
    }

    UserAccount *users = NULL;
    size_t ucount = 0;
    if (storage_read_users(&users, &ucount) != 0) {
        storage_unlock();
        if (err_buf) snprintf(err_buf, err_sz, "Unable to read user store");
        return -1;
    }

    int idx = -1;
    for (size_t i = 0; i < ucount; ++i) {
        if (cgi_strcasecmp(users[i].username, username) == 0) {
            idx = (int)i;
            break;
        }
    }

    if (idx < 0 || !auth_verify_password(current_pw, users[idx].password_hash)) {
        free(users);
        storage_unlock();
        if (err_buf) snprintf(err_buf, err_sz, "Current password is incorrect");
        return -1;
    }

    if (auth_hash_password(new_pw, users[idx].password_hash,
                           sizeof(users[idx].password_hash)) != 0) {
        free(users);
        storage_unlock();
        if (err_buf) snprintf(err_buf, err_sz, "Failed to hash new password");
        return -1;
    }

    int rc = storage_write_users(users, ucount);
    free(users);
    storage_unlock();

    if (rc != 0) {
        if (err_buf) snprintf(err_buf, err_sz, "Failed to save updated password");
        return -1;
    }
    return 0;
}
