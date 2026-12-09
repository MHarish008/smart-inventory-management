#ifndef AUTH_H
#define AUTH_H

#include "cgi_utils.h"
#include "storage.h"

#define SESSION_COOKIE_NAME "SIMS_SESSION"
#define SESSION_TTL_SECONDS 28800L /* 8 hours */

/* Initialize default admin account if users.dat does not exist yet. */
int auth_ensure_default_admin(void);

/* Hash a password with PBKDF2-HMAC-SHA256 and random 16-byte salt. */
int auth_hash_password(const char *password, char *out_hash, size_t out_sz);

/* Verify a password against stored PBKDF2-HMAC-SHA256 hash. Returns 1 if match, 0 otherwise. */
int auth_verify_password(const char *password, const char *stored_hash);

/* Authenticate user and create persistent session. Returns 0 on success, -1 on failure. */
int auth_login(const char *username, const char *password,
               UserSession *out_session, char *err_buf, size_t err_sz);

/* Verify incoming CGI request has valid authenticated session (and CSRF token if required). */
int auth_verify_request(const CgiRequest *req, UserSession *out_session,
                        int require_csrf, char *err_buf, size_t err_sz);

/* Destroy session by token. */
int auth_logout(const char *token);

/* Change user password after verifying current password. */
int auth_change_password(const char *username, const char *current_pw,
                         const char *new_pw, char *err_buf, size_t err_sz);

#endif /* AUTH_H */
