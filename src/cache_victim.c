/* STUDENT FILE: Part 3 - Direct-mapped L1 plus victim cache.
 * Implement only this mode here; cache.c supplies initialization/dispatch.
 * Keep helpers static and in this file. Do not call another student module.
 * Record CPU and lookup events through stats_record(). Memory transfers
 * record their own events automatically; never record those twice.
 */
#include "cache_impl.h"
#include "memory.h"
#include "stats.h"
#include <string.h>

static uint32_t victim_l1_block_number(uint32_t index, uint32_t tag)
{
    return tag * L1_LINES + index;
}

/* Returns victim entry index on hit, or -1 on miss. */
static int victim_find_block(Cache *cache, uint32_t block_number)
{
    for (uint32_t i = 0; i < VICTIM_BLOCKS; ++i) {
        VictimEntry *v_entry = &cache->victim[i];
        if (v_entry->valid && v_entry->block_number == block_number) {
            return (int)i;
        }
    }
    return -1;
}

/* Chooses lowest-numbered invalid victim entry if available, else LRU entry. */
static uint32_t victim_select_slot(Cache *cache)
{
    if (!cache->victim[0].valid) {
        return 0;
    }

    uint32_t lru_idx = 0;
    uint64_t oldest_used = cache->victim[0].last_used;
    for (uint32_t i = 1; i < VICTIM_BLOCKS; ++i) {
        if (!cache->victim[i].valid) {
            return i;
        }
        if (cache->victim[i].last_used < oldest_used) {
            oldest_used = cache->victim[i].last_used;
            lru_idx = i;
        }
    }
    return lru_idx;
}

static L1Line *victim_prepare_access(Cache *cache, uint32_t address)
{
    uint32_t block_number = address / BLOCK_SIZE;
    uint32_t index = block_number % L1_LINES;
    uint32_t tag = block_number / L1_LINES;
    L1Line *l1_entry = &cache->l1[index];

    /* 1. L1 lookup */
    if (l1_entry->valid && l1_entry->tag == tag) {
        stats_record(EVENT_L1_HIT);
        l1_entry->last_used = ++cache->clock;
        return l1_entry;
    }

    stats_record(EVENT_L1_MISS);

    /* 2. Victim cache lookup (only on L1 miss) */
    int v_idx = victim_find_block(cache, block_number);
    if (v_idx >= 0) {
        stats_record(EVENT_VICTIM_HIT);
        VictimEntry *v_entry = &cache->victim[v_idx];

        if (l1_entry->valid) {
            /* Swap L1 block and matching victim entry */
            uint8_t temp_data[BLOCK_SIZE];
            memcpy(temp_data, l1_entry->data, BLOCK_SIZE);
            bool temp_dirty = l1_entry->dirty;
            uint32_t old_block = victim_l1_block_number(index, l1_entry->tag);

            memcpy(l1_entry->data, v_entry->data, BLOCK_SIZE);
            l1_entry->dirty = v_entry->dirty;
            l1_entry->tag = tag;
            l1_entry->valid = true;

            memcpy(v_entry->data, temp_data, BLOCK_SIZE);
            v_entry->block_number = old_block;
            v_entry->dirty = temp_dirty;
            v_entry->valid = true;
            v_entry->last_used = ++cache->clock;
        } else {
            /* Move victim block to invalid L1 line and invalidate victim entry */
            memcpy(l1_entry->data, v_entry->data, BLOCK_SIZE);
            l1_entry->dirty = v_entry->dirty;
            l1_entry->tag = tag;
            l1_entry->valid = true;

            v_entry->valid = false;
        }

        l1_entry->last_used = ++cache->clock;
        return l1_entry;
    }

    /* 3. Victim miss */
    stats_record(EVENT_VICTIM_MISS);

    if (l1_entry->valid) {
        /* Move valid L1 block into victim cache */
        uint32_t target_v_slot = victim_select_slot(cache);
        VictimEntry *v_entry = &cache->victim[target_v_slot];

        /* Write back evicted dirty victim block before overwriting */
        if (v_entry->valid && v_entry->dirty) {
            memory_write_block(v_entry->block_number * BLOCK_SIZE, v_entry->data);
        }

        uint32_t old_block = victim_l1_block_number(index, l1_entry->tag);
        memcpy(v_entry->data, l1_entry->data, BLOCK_SIZE);
        v_entry->block_number = old_block;
        v_entry->dirty = l1_entry->dirty;
        v_entry->valid = true;
        v_entry->last_used = ++cache->clock;
    }

    /* Fetch requested block from memory into L1 */
    memory_read_block(block_number * BLOCK_SIZE, l1_entry->data);
    l1_entry->valid = true;
    l1_entry->dirty = false;
    l1_entry->tag = tag;
    l1_entry->last_used = ++cache->clock;

    return l1_entry;
}

uint8_t victim_read(Cache *cache, uint32_t address)
{
    stats_record(EVENT_CPU_READ);

    uint32_t offset = address % BLOCK_SIZE;
    L1Line *l1_entry = victim_prepare_access(cache, address);
    return l1_entry->data[offset];
}

void victim_write(Cache *cache, uint32_t address, uint8_t value)
{
    stats_record(EVENT_CPU_WRITE);

    uint32_t offset = address % BLOCK_SIZE;
    L1Line *l1_entry = victim_prepare_access(cache, address);
    l1_entry->data[offset] = value;
    l1_entry->dirty = true;
}

/* Flushes L1 first (increasing index), then victim entries (increasing index). */
void victim_flush(Cache *cache)
{
    for (uint32_t index = 0; index < L1_LINES; ++index) {
        L1Line *l1_entry = &cache->l1[index];
        if (l1_entry->valid && l1_entry->dirty) {
            uint32_t block_number = victim_l1_block_number(index, l1_entry->tag);
            memory_write_block(block_number * BLOCK_SIZE, l1_entry->data);
            l1_entry->dirty = false;
        }
    }

    for (uint32_t i = 0; i < VICTIM_BLOCKS; ++i) {
        VictimEntry *v_entry = &cache->victim[i];
        if (v_entry->valid && v_entry->dirty) {
            memory_write_block(v_entry->block_number * BLOCK_SIZE, v_entry->data);
            v_entry->dirty = false;
        }
    }
}