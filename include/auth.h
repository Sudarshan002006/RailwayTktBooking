/*
 * auth.h - User accounts (salted, iterated SHA-256 passwords) and sessions.
 */
#ifndef AUTH_H
#define AUTH_H

#include <stddef.h>
#include "model.h"

int  auth_find_user(App *app, const char *username);
int  auth_register(App *app, const char *username, const char *fullname,
                   const char *password, int is_admin, char *err, size_t errn);
int  auth_login(App *app, const char *username, const char *password);
int  auth_verify(const App *app, int user, const char *password);
void auth_set_password(App *app, int user, const char *password);
int  auth_password_ok(const char *password, char *err, size_t errn);

const char *auth_new_session(App *app, int user);
int  auth_session_user(App *app, const char *token);
void auth_end_session(App *app, const char *token);

void auth_random_hex(char *out, size_t nchars);

#endif /* AUTH_H */
