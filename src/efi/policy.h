#pragma once
#include <stdint.h>

typedef struct {
    uint8_t kind[16], id[16];
    uint64_t start, blocks;
    char name[37];
} Binding;

typedef struct {
    Binding part;
    uint8_t internal, logical, available;
    uint32_t block_size;
    void *handle;
} Candidate;

enum Destination { ANDROID, LINUX, MENU };
enum StockState { STOCK_UNKNOWN, STOCK_NORMAL, STOCK_UNCONFIRMED, STOCK_MERGING, STOCK_RECOVERY };
typedef struct {
    uint8_t stock, selected, settings_valid, board_matches;
} Request;

void *choose_volume(const Binding *target, const Candidate *items, unsigned long long count);
enum Destination decide(const Request *request);
int entry_id(const char *name);
