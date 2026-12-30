// SPDX-License-Identifier: GPL-3.0-only
// Read-only adapter for the same Freedom disk reader used by kShimC.
#include "native_disk.h"
#include "boot_disk_load.h"
#include "boot_disk_binding.h"
#include "boot_ext4.h"
#include "armada_disk_boot_key.h"
#include <bearssl_hash.h>
#include <string.h>

enum { SECTOR=4096, STRIPE=16, SLOTS=8 };
typedef struct {
    uint8_t pages[SLOTS][STRIPE*SECTOR];
    uint8_t work[KSHIM_EXT4_SCRATCH_BYTES];
    uint8_t metadata[4096],tree[256*1024];
    uint64_t tag[SLOTS];
    unsigned used,seq,stamp[SLOTS];
    const DiskSource *source;
    const DiskBuffers *buffers;
} DiskCache;
_Static_assert(sizeof(DiskCache)<=FABL_DISK_SCRATCH,"disk scratch overflow");

// The parser needs single sectors and accepts unaligned destinations.
// Only full, aligned stripes are submitted to the firmware.
static int cached_read(void *ctx,uint64_t block,uint32_t count,void *to) {
    DiskCache *cache=ctx;
    const DiskSource *d=cache->source;
    uint8_t *p=to;
    if (!p || !count || block>=d->blocks || count>d->blocks-block) return -1;
    while (count) {
        uint64_t first=block-block%STRIPE;
        // Fragmented #13 alternates between extent nodes and data pages.
        unsigned i=0,old=0;
        for (;i<SLOTS;i++) {
            if (!(cache->used&(1u<<i)) || cache->tag[i]==first) break;
            if (cache->stamp[i]<cache->stamp[old]) old=i;
        }
        if (i==SLOTS) i=old;
        size_t n=STRIPE-(size_t)(block-first);
        if (n>count) n=count;
        if (!(cache->used&(1u<<i)) || cache->tag[i]!=first) {
            cache->used&=~(1u<<i);
            if (d->read(d->context,first,STRIPE,cache->pages[i])) return -1;
            cache->tag[i]=first;
            cache->used|=1u<<i;
        }
        cache->stamp[i]=++cache->seq;
        memcpy(p,cache->pages[i]+(block-first)*SECTOR,n*SECTOR);
        p+=n*SECTOR;
        block+=n;
        count-=(uint32_t)n;
    }
    return 0;
}

static int matches(const DiskPin *pin,const void *bytes,size_t n) {
    if (!pin->bytes || n!=pin->bytes) return 0;
    uint8_t digest[32];
    br_sha256_context sha;
    br_sha256_init(&sha);
    br_sha256_update(&sha,bytes,n);
    br_sha256_out(&sha,digest);
    return !memcmp(digest,pin->digest,sizeof digest);
}

static int named(const struct kshim_blockdev *device,const struct kshim_partition *part,
                 const DiskPin *pin,void *buf,size_t capacity) {
    DiskCache *c=device->ctx;
    size_t n=0;
    return pin->bytes<=capacity &&
        !kshim_ext4_read_file(device,part,pin->path,buf,pin->bytes,&n,c->work,sizeof c->work) &&
        matches(pin,buf,n);
}

static int private_buffers(void *ctx,const void *tree,size_t bytes,
                           struct kshim_disk_boot_buffers *out) {
    const DiskCache *c=ctx;
    const DiskSource *d=c->source;
    const DiskBuffers *b=c->buffers;
    if (!matches(&d->board,tree,bytes)) return -1;
    *out=(struct kshim_disk_boot_buffers){
        b->kernel,d->kernel.bytes,b->initrd,d->initrd.bytes,b->board,d->board.bytes
    };
    return 0;
}

const char *fabl_disk_read(const DiskSource *d,const DiskBuffers *b) {
    if (!d || !d->blocks || d->blocks%STRIPE || !d->read || !d->uuid || !d->commit ||
        !d->root_uuid || !d->signed_args || !d->expected_args || !d->count || !d->metadata || !b || !b->kernel || !b->initrd || !b->board ||
        !b->scratch || ((uintptr_t)b->scratch&(SECTOR-1))) return "ARM64_ARGUMENT";
    DiskCache *c=b->scratch;
    c->source=d;c->buffers=b;c->used=0;c->seq=0;
    const struct kshim_blockdev dev={.ctx=c,.block_size=SECTOR,.block_count=d->blocks,.read=cached_read};
    const struct kshim_partition part={.first_lba=0,.last_lba=d->blocks-1};
    uint8_t uuid[16];
    if (kshim_ext4_read_uuid(&dev,&part,uuid,c->work,sizeof c->work) ||
        memcmp(uuid,d->uuid,sizeof uuid)) return "ARM64_VOLUME";
    struct kshim_disk_binding binding;
    if (!named(&dev,&part,&d->binding,c->metadata,sizeof c->metadata) ||
        kshim_disk_binding_decode(c->metadata,d->binding.bytes,&binding) ||
        binding.version || binding.index || binding.serial ||
        memcmp(binding.commit,d->commit,sizeof binding.commit)) return "ARM64_BINDING";
    for (size_t i=0;i<d->count;i++)
        if (!named(&dev,&part,d->metadata+i,c->metadata,sizeof c->metadata)) return "ARM64_METADATA";

    struct kshim_disk_boot_buffers out={0};
    struct kshim_disk_manifest manifest;
    if (kshim_disk_boot_read(&dev,&part,armada_disk_boot_key,2,d->recovery,
            c->tree,sizeof c->tree,private_buffers,c,&out,&manifest,c->work,sizeof c->work))
        return "ARM64_DISK_REJECTED";
    if (manifest.kernel_bytes!=d->kernel.bytes || manifest.initrd_bytes!=d->initrd.bytes ||
        manifest.dtb_bytes!=d->board.bytes || memcmp(manifest.kernel_sha256,d->kernel.digest,32) ||
        memcmp(manifest.initrd_sha256,d->initrd.digest,32) ||
        memcmp(manifest.dtb_sha256,d->board.digest,32)) return "ARM64_PROFILE";

    if (!named(&dev,&part,&d->manifest,c->metadata,sizeof c->metadata) ||
        !named(&dev,&part,&d->signature,c->metadata,sizeof c->metadata)) return "ARM64_METADATA";
    struct kshim_disk_entry entry={.diagnostic=false,.recovery=d->recovery};
    memcpy(entry.boot_uuid,d->uuid,sizeof entry.boot_uuid);
    memcpy(entry.root_uuid,d->root_uuid,sizeof entry.root_uuid);
    char *args=(char *)c->metadata;
    if (kshim_disk_bootargs(args,d->signed_args,&entry,&binding,2,0) ||
        strcmp(args,d->expected_args)) return "ARM64_ARGUMENTS";

    // Read the BLS names independently. Both copies must match the signed digests.
    c->used=0;
    if (!named(&dev,&part,&d->kernel,b->kernel,d->kernel.bytes)) return "ARM64_BLS_KERNEL";
    if (!named(&dev,&part,&d->initrd,b->initrd,d->initrd.bytes)) return "ARM64_BLS_INITRD";
    return NULL;
}
