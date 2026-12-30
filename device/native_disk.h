// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include <stddef.h>
#include <stdint.h>

typedef struct {
    const char *path;
    uint32_t bytes;
    const uint8_t *digest;
} DiskPin;

typedef struct {
    void *context;
    int (*read)(void *,uint64_t,uint32_t,void *);
    uint64_t blocks;
    const uint8_t *uuid;
    const uint8_t *root_uuid;
    const char *commit,*signed_args,*expected_args;
    int recovery;
    DiskPin binding,kernel,initrd,board,manifest,signature;
    const DiskPin *metadata;
    size_t count;
} DiskSource;

typedef struct {
    void *kernel,*initrd,*board,*scratch;
} DiskBuffers;

typedef struct {uint64_t lo,hi;} MemorySpan;
typedef struct {
    MemorySpan fixed[128];
    size_t count;
    uint64_t examined,runtime_gap,reserved_gap;
} DiskCoverage;
int fabl_disk_coverage(const void *,size_t,DiskCoverage *);
void fabl_disk_compare(DiskCoverage *,uint64_t,uint64_t,int);

#define FABL_DISK_SCRATCH (1024u * 1024u)
const char *fabl_disk_read(const DiskSource *,const DiskBuffers *);
int fabl_prepare_image(void *,size_t,size_t,uint64_t);
int fabl_check_handoff_tree(const void *,size_t,uint64_t,uint64_t);
