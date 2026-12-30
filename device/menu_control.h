// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <stdint.h>
#include <stddef.h>

typedef enum {
    REMOTE_NONE, REMOTE_UP, REMOTE_DOWN, REMOTE_SELECT, REMOTE_BACK,
    REMOTE_ANDROID, REMOTE_LINUX, REMOTE_EDL_PAGE, REMOTE_RECOVERY_PAGE,
    REMOTE_LOADER_PAGE
} RemoteKey;

typedef struct {
    uint8_t nonce[16], sig[64];
    unsigned phase;
    uint64_t started;
} MenuAuth;

void menu_clear(MenuAuth *session);
int menu_begin(MenuAuth *session,const uint8_t nonce[16],uint64_t now);
int menu_piece(MenuAuth *session,const char *s,size_t len,uint64_t now);
RemoteKey menu_accept(MenuAuth *session,const uint8_t public_key[32],
                      const char *s,size_t len,uint64_t now);
