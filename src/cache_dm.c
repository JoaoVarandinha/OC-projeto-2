/* STUDENT FILE: Part 1 - Direct-mapped cache.
 * Implement only this mode here; cache.c supplies initialization/dispatch.
 * Keep helpers static and in this file. Do not call another student module.
 * Record CPU and lookup events through stats_record(). Memory transfers
 * record their own events automatically; never record those twice.
 */
#include "cache_impl.h"
#include "memory.h"
#include "stats.h"

static uint32_t dm_block_number(uint32_t index, uint32_t tag)
{
    return tag * L1_LINES + index;
}

/* Returns the L1 line holding the requested block, fetching it on a miss. */
static L1Line *dm_prepare_access(Cache *cache, uint32_t address)
{
    uint32_t block_number = address / BLOCK_SIZE;
    uint32_t index = block_number % L1_LINES;
    uint32_t tag = block_number / L1_LINES;
    L1Line *entry = &cache->l1[index];

    if (entry->valid && entry->tag == tag) {
        stats_record(EVENT_L1_HIT);
    } else {
        stats_record(EVENT_L1_MISS);

        if (entry->valid && entry->dirty) {
            uint32_t old_block = dm_block_number(index, entry->tag);
            memory_write_block(old_block * BLOCK_SIZE, entry->data);
        }

        memory_read_block(block_number * BLOCK_SIZE, entry->data);
        entry->valid = true;
        entry->dirty = false;
        entry->tag = tag;
    }

    entry->last_used = ++cache->clock;
    return entry;
}

uint8_t dm_read(Cache *cache, uint32_t address)
{
    stats_record(EVENT_CPU_READ);

    uint32_t offset = address % BLOCK_SIZE;
    L1Line *entry = dm_prepare_access(cache, address);
    return entry->data[offset];
}

void dm_write(Cache *cache, uint32_t address, uint8_t value)
{
    stats_record(EVENT_CPU_WRITE);

    uint32_t offset = address % BLOCK_SIZE;
    L1Line *entry = dm_prepare_access(cache, address);
    entry->data[offset] = value;
    entry->dirty = true;
}

void dm_flush(Cache *cache)
{
    for (uint32_t index = 0; index < L1_LINES; ++index) {
        L1Line *entry = &cache->l1[index];
        if (entry->valid && entry->dirty) {
            uint32_t block_number = dm_block_number(index, entry->tag);
            memory_write_block(block_number * BLOCK_SIZE, entry->data);
            entry->dirty = false;
        }
    }
}