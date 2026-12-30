#include "policy.h"

static int same(const uint8_t *a, const uint8_t *b, unsigned n) {
    for (unsigned i = 0; i < n; i++)
        if (a[i] != b[i]) return 0;
    return 1;
}

void *choose_volume(const Binding *target, const Candidate *items, unsigned long long count) {
    void *found = 0;
    if (!target || !items) return 0;
    for (unsigned long long i = 0; i < count; i++) {
        const Candidate *c = &items[i];
        const Binding *p = &c->part;
        if (!c->internal || !c->logical) continue;
        int match_id = same(p->id, target->id, 16);
        int match_name = same((const uint8_t *)p->name, (const uint8_t *)target->name, 37);
        if (!match_id && !match_name) continue;
        if (!match_id || !match_name || found || !c->handle || !c->available ||
            c->block_size != 4096 || !same(p->kind, target->kind, 16) ||
            p->start != target->start || p->blocks != target->blocks)
            return 0;
        found = c->handle;
    }
    return found;
}

enum Destination decide(const Request *r) {
    if (!r || r->stock != STOCK_NORMAL || r->board_matches != 1 || r->settings_valid != 1)
        return ANDROID;
    return r->selected == LINUX || r->selected == MENU ? r->selected : ANDROID;
}

int entry_id(const char *s) {
    const char *prefix = "armada-ostree-", *suffix = ".conf";
    if (!s) return 0;
    while (*prefix) if (*s++ != *prefix++) return 0;
    if (*s < '1' || *s > '9') return 0;
    unsigned n = 0;
    while (*s >= '0' && *s <= '9') {
        if (++n > 9) return 0;
        s++;
    }
    while (*suffix) if (*s++ != *suffix++) return 0;
    return !*s;
}
