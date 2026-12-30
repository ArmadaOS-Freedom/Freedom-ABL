// SPDX-License-Identifier: GPL-3.0-or-later
// One host signature per command. Queries never execute UI actions.
#include "menu_control.h"
#include "monocypher-ed25519.h"

void menu_clear(MenuAuth *s) {
    *s=(MenuAuth){0};
}

int menu_begin(MenuAuth *s,const uint8_t nonce[16],uint64_t now) {
    menu_clear(s);
    unsigned nonzero=0;
    for (unsigned i=0;i<16;i++) nonzero|=s->nonce[i]=nonce[i];
    s->started=now;
    s->phase=!!nonzero;
    return !!nonzero;
}

static int nibble(char v) {
    if (v>='0' && v<='9') return v-'0';
    if (v>='a' && v<='f') return v-'a'+10;
    return -1;
}

int menu_piece(MenuAuth *s,const char *p,size_t n,uint64_t now) {
    if (!s->phase || s->phase>3 || now-s->started>12000 ||
        n!=(s->phase==3?42u:46u) || p[0]!='0'+(int)s->phase || p[1]!=' ') goto fail;
    unsigned pos=(s->phase-1)*22;
    for (size_t i=2;i<n;i+=2) {
        int a=nibble(p[i]),b=nibble(p[i+1]);
        if (a<0 || b<0) goto fail;
        s->sig[pos++]=(uint8_t)(16*a+b);
    }
    s->phase++;
    return 1;
fail:
    menu_clear(s);
    return 0;
}

RemoteKey menu_accept(MenuAuth *s,const uint8_t pub[32],
                      const char *cmd,size_t len,uint64_t now) {
    static const struct { const char *name; RemoteKey code; } actions[]={
        {"up",REMOTE_UP},{"down",REMOTE_DOWN},{"select",REMOTE_SELECT},{"back",REMOTE_BACK},
        {"android",REMOTE_ANDROID},{"linux",REMOTE_LINUX},{"edl-menu",REMOTE_EDL_PAGE},
        {"recovery-menu",REMOTE_RECOVERY_PAGE},{"loader-menu",REMOTE_LOADER_PAGE}
    };
    static const char domain[]="TB323FU FABL menu v1";
    RemoteKey result=REMOTE_NONE;
    if (s->phase==4 && now-s->started<=12000 && len>0 && len<=16) {
        for (unsigned i=0;i<sizeof actions/sizeof *actions;i++) {
            const char *name=actions[i].name;
            size_t j=0;
            while (j<len && name[j] && name[j]==cmd[j]) ++j;
            if (j!=len || name[j]) continue;
            uint8_t message[sizeof domain+16+16];
            for (j=0;j<sizeof domain;j++) message[j]=(uint8_t)domain[j];
            for (j=0;j<16;j++) message[sizeof domain+j]=s->nonce[j];
            for (j=0;j<len;j++) message[sizeof domain+16+j]=(uint8_t)cmd[j];
            if (crypto_ed25519_check(s->sig,pub,message,sizeof domain+16+len)==0)
                result=actions[i].code;
            break;
        }
    }
    menu_clear(s);
    return result;
}
