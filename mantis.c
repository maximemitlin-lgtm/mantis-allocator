#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <sys/mman.h>

#include "mantis.h"

static void *heap_start = NULL;
static void *arena_void = NULL;
static void *user_heap_start = NULL;

unsigned long int s = 419430400 / 2, *ps = &s;

OccList *occList = NULL;
FreeList *freeList = NULL;

void *mantalloc(int size)
{
    if (!heap_start)
    {
        arena_void = mmap(NULL, *ps + 12,
                          PROT_READ | PROT_WRITE,
                          MAP_PRIVATE | MAP_ANONYMOUS,
                          -1, 0);
        heap_start = (char *)arena_void + 12;
        freeList = mmap(NULL, 8192, PROT_READ | PROT_WRITE,
                        MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
        freeList->sizes = (freeSlot *)((char *)freeList + sizeof(FreeList));
        freeList->capacity = 256;
        freeList->sizes[0].size = *ps / 16;
        freeList->sizes[0].head = heap_start;
        occList = occList_create(256);
        user_heap_start = freeList->sizes[0].head;
    }

    int freePoolSize = freeList->sizes[0].size;
    if (size <= 12)
        size = 16;
    else if (size % 16 <= 12)
        size = (size / 16) * 16;
    else
        size = ((size + 15) / 16) * 16;

    int requiredUnits = (size <= 8192 * 16) ? (size / 16 + 1) : (((size + 511) / 512) * 32 + 1);

    if (freePoolSize >= requiredUnits)
    {
        BlockHeader *new = freeList->sizes[0].head;

        if (size <= 8192 * 16)
        {
            int RSize = size / 16;
            new->size = RSize + 32768;
            freeList->sizes[0].head = (char *)(freeList->sizes[0].head) + RSize * 16 + sizeof(BlockHeader) + 12;
            freeList->sizes[0].size -= (RSize + 1);
            BlockHeader *next = (BlockHeader *)freeList->sizes[0].head;
            next->prev = new->size;
        }
        else
        {
            int RSize = (size + 511) / 512;
            short idx = OccList_set(occList, RSize);
            new->size = idx + 49152;
            freeList->sizes[0].head = (char *)(freeList->sizes[0].head) + RSize * 512 + sizeof(BlockHeader) + 12;
            freeList->sizes[0].size -= (RSize * 32 + 1);
            BlockHeader *next = (BlockHeader *)freeList->sizes[0].head;
            next->prev = new->size;
        }

        return (char *)new + sizeof(BlockHeader);
    }
    else
    {
        return allocFromFreeList(freeList, size);
    }
}

// returns the size from freeList or occList
// recives the size from blockheader
int getSize(int size)
{
    int isOccupied = 32768 & size;

    if (isOccupied)
    {
        if (size & 16384)
        {
            int idx = size & ~49152;
            return occList->data[idx].size * 32;
        }
        else
        {
            return (size & ~49152);
        }
    }
    else
    {
        int idx = size & ~49152;
        return freeList->sizes[idx].size;
    }
}

OccList *occList_create(int capacity)
{
    OccList *map = mantalloc(sizeof(OccList));
    if (!map)
        exit(1);

    map->data = mantalloc(sizeof(Slot) * capacity);
    if (!map->data)
        exit(1);

    map->size = 0;
    map->capacity = capacity;

    for (int i = 0; i < capacity; i++)
    {
        map->data[i].size = 0;
        map->data[i].occupied = 0;
    }

    return map;
}

short OccList_set(OccList *m, int required_size)
{
    if (!m || !m->data)
        exit(1);

    short idx = required_size % m->capacity;

    while (m->data[idx].size != 0 && m->data[idx].size != required_size)
    {
        idx = (idx + 1) % m->capacity;
    }

    if (m->data[idx].size == required_size)
    {
        m->data[idx].occupied++;
        return idx;
    }

    m->data[idx].size = required_size;
    m->data[idx].occupied++;
    m->size++;

    if ((float)(m->size) / m->capacity > 0.7)
        occlist_rehash(m);

    return idx;
}

FreeList *freelist_create(int capacity)
{
    FreeList *map = mantalloc(sizeof(FreeList));
    if (!map)
        exit(1);

    map->sizes = mantalloc(sizeof(freeSlot) * capacity);
    if (!map->sizes)
        exit(1);

    map->size = 0;
    map->capacity = capacity;

    for (int i = 0; i < capacity; i++)
    {
        map->sizes[i].size = 0;
        map->sizes[i].head = NULL;
    }

    return map;
}

// pb needed later for thread safety
FreeList *freelist_rehash(FreeList *m)
{
    if (!m || !m->sizes)
        exit(1);

    freeSlot *buf = mantalloc(sizeof(freeSlot) * 2 * m->capacity);
    if (!buf)
        exit(1);

    for (int i = 0; i < m->capacity * 2; i++)
    {
        buf[i].size = 0;
        buf[i].head = NULL;
    }

    buf[0].size = m->sizes[0].size;
    buf[0].head = m->sizes[0].head;

    for (int i = 1; i < m->capacity; i++)
    {
        if (m->sizes[i].head != NULL)
        {
            uint32_t idx = (m->sizes[i].size % (m->capacity * 2 - 1)) + 1;
            while (buf[idx].head != NULL)
                idx = (idx % (m->capacity * 2 - 1)) + 1;
            buf[idx].size = m->sizes[i].size;
            buf[idx].head = m->sizes[i].head;
        }
    }

    m->sizes = buf;
    m->capacity *= 2;
    return m;
}

void occlist_rehash(OccList *m)
{
    if (!m || !m->data)
        exit(1);

    Slot *buf = mantalloc(sizeof(Slot) * 2 * m->capacity);
    if (!buf)
        exit(1);

    for (int i = 0; i < m->capacity * 2; i++)
    {
        buf[i].size = 0;
        buf[i].occupied = 0;
    }

    for (int i = 0; i < m->capacity; i++)
    {
        if (m->data[i].occupied != 0)
        {
            uint32_t idx = m->data[i].size % (m->capacity * 2);
            while (buf[idx].occupied != 0)
                idx = (idx + 1) % (m->capacity * 2);
            buf[idx].size = m->data[i].size;
            buf[idx].occupied = m->data[i].occupied;
        }
    }

    m->data = buf;
    m->capacity *= 2;
}

// looks for free block in free list with at least required size
// if no such block it makes an arena for it
void *allocFromFreeList(FreeList *m, int required_size)
{
    if (!m || !m->sizes)
        exit(1);

    int rSize = 0;
    int unitsNeeded = 0;
    if (required_size <= 8192 * 16)
    {
        rSize = required_size / 16;
        unitsNeeded = rSize;
    }
    else
    {
        rSize = (required_size + 511) / 512;
        unitsNeeded = rSize * 32;
    }

    int idx = (unitsNeeded % (m->capacity - 1)) + 1;
    int startIdx = idx;

    while (m->sizes[idx].size < unitsNeeded || m->sizes[idx].head == NULL)
    {
        idx = (idx % (m->capacity - 1)) + 1;
        if (idx == startIdx)
            return NULL;
    }

    void *res = m->sizes[idx].head;
    BlockHeader *BHRes = (BlockHeader *)((char *)res - sizeof(BlockHeader));
    int totalFreeUnits = m->sizes[idx].size;

    removeFromFreeList(BHRes);

    int remainingUnits = totalFreeUnits - unitsNeeded - 1;

    if (required_size <= 8192 * 16)
        BHRes->size = 32768 + rSize;
    else
        BHRes->size = 49152 + OccList_set(occList, rSize);

    if (remainingUnits >= 1)
    {
        BlockHeader *BHNew = (BlockHeader *)((char *)BHRes + (unitsNeeded + 1) * 16);
        void *newHead = (char *)BHNew + sizeof(BlockHeader);
        BHNew->prev = BHRes->size;
        BHNew->size = free_list_set(remainingUnits, newHead);

        BlockHeader *after = (BlockHeader *)((char *)BHNew + (remainingUnits + 1) * 16);
        after->prev = BHNew->size;
    }
    else
    {
        if (remainingUnits == 0)
        {
            if (required_size <= 8192 * 16)
                BHRes->size += 1;
        }
        BlockHeader *after = (BlockHeader *)((char *)BHRes + (totalFreeUnits + 1) * 16);
        after->prev = BHRes->size;
    }

    return res;
}

// puts a new free block in freeList as a new head of a new block
// or as a head of already existing freeList
// return index of blok in freeList
// sets pointers in new head and previous if exists
// size is divided by 16 already
short free_list_set(int size, void *head)
{
    int idx = (size % (freeList->capacity - 1)) + 1;
    while (freeList->sizes[idx].size != size && freeList->sizes[idx].head != NULL)
    {
        idx = (idx % (freeList->capacity - 1)) + 1;
    }

    if (freeList->sizes[idx].head == NULL)
    {
        freeList->sizes[idx].size = size;
        freeList->sizes[idx].head = head;
        freeBlockInfo *curr = (freeBlockInfo *)head;
        curr->next = NULL;
        curr->prev = NULL;
        return idx;
    }
    else
    {
        freeListBlockSetParams(head, freeList->sizes[idx].head);
        freeList->sizes[idx].head = head;
        return idx;
    }
}

// sets new FreeBlockInfo
// works inside free blocks
void freeListBlockSetParams(void *NewHead, void *PrevHead)
{
    freeBlockInfo *prev = (freeBlockInfo *)PrevHead;
    freeBlockInfo *new = (freeBlockInfo *)NewHead;
    prev->next = new;
    new->prev = prev;
    new->next = NULL;
}

void absorbIntoPool(BlockHeader *block)
{
    int isOccupied = block->size & 32768;
    int units = getSize(block->size);

    if (!isOccupied)
    {
        removeFromFreeList(block);
    }

    freeList->sizes[0].head = (void *)block;
    freeList->sizes[0].size += (units + 1);
    block->size = 0;
}

void mantfree(void *pointer)
{
    if (!pointer)
        exit(1);

    BlockHeader *currHeader = (BlockHeader *)((char *)pointer - sizeof(BlockHeader));

    if (!(currHeader->size & 32768))
        exit(1);

    int units = getSize(currHeader->size);

    if (currHeader->size & 16384)
    {
        outOfOcclist(currHeader);
    }

    BlockHeader *next = (BlockHeader *)((char *)currHeader + (units + 1) * 16);
    int nextOccupied = next->size & 32768;

    BlockHeader *prev = NULL;
    int prevOccupied = 1;

    if ((char *)currHeader != (char *)user_heap_start)
    {
        int prevUnits = getSize(currHeader->prev);
        prev = (BlockHeader *)((char *)currHeader - (prevUnits + 1) * 16);
        prevOccupied = prev->size & 32768;
    }

    int nextIsPool = (!nextOccupied && (void *)next == freeList->sizes[0].head);

    if (!prevOccupied && !nextOccupied)
    {
        if (nextIsPool)
        {
            absorbIntoPool(currHeader);
            absorbIntoPool(prev);
        }
        else
        {
            joinThreeBlocks(prev, currHeader, next);
        }
        return;
    }

    if (!prevOccupied && nextOccupied)
    {
        joinTwoBlocks(prev, currHeader);
        return;
    }

    if (prevOccupied && !nextOccupied)
    {
        if (nextIsPool)
        {
            absorbIntoPool(currHeader);
        }
        else
        {
            joinTwoBlocks(currHeader, next);
        }
        return;
    }
    if (prevOccupied && nextOccupied)
    {
        void *head = (void *)((char *)currHeader + sizeof(BlockHeader));
        currHeader->size = free_list_set(units, head);
        next->prev = currHeader->size;
        return;
    }
}

void outOfOcclist(BlockHeader *block)
{
    int idx = block->size & ~49152;
    if (occList->data[idx].occupied-- == 1)
        occList->data[idx].size = 0;
}

// write down their sizes
// remove all info about blocks from their freelists
// put the new free block in freeList with all params
BlockHeader *joinTwoBlocks(BlockHeader *first, BlockHeader *second)
{
    void *head = (void *)((char *)first + sizeof(BlockHeader));
    int sizeFirst = (first->size & 32768) ? getSize(first->size) : freeList->sizes[first->size].size;
    int sizeSecond = (second->size & 32768) ? getSize(second->size) : freeList->sizes[second->size].size;
    if (!(first->size & 32768))
        removeFromFreeList(first);
    if (!(second->size & 32768))
        removeFromFreeList(second);
    int resSize = sizeFirst + sizeSecond + 1;
    first->size = free_list_set(resSize, head);
    int newUnits = getSize(first->size);
    BlockHeader *after = (BlockHeader *)((char *)first + (newUnits + 1) * 16);
    after->prev = first->size;
    return first;
}

// write down their sizes
// remove all info about blocks from their freelists
// put the new free block in freeList with all params
BlockHeader *joinThreeBlocks(BlockHeader *first, BlockHeader *second, BlockHeader *third)
{
    void *head = (void *)((char *)first + sizeof(BlockHeader));
    int sizeFirst = freeList->sizes[first->size].size;
    int sizeSecond = getSize(second->size);
    int sizeThird = freeList->sizes[third->size].size;
    removeFromFreeList(first);
    removeFromFreeList(third);
    int resSize = sizeFirst + sizeSecond + sizeThird + 2;
    first->size = free_list_set(resSize, head);
    int newUnits = getSize(first->size);
    BlockHeader *after = (BlockHeader *)((char *)first + (newUnits + 1) * 16);
    after->prev = first->size;
    return first;
}

// removing info about this block from evrywhere
// no adding or returning any info
void removeFromFreeList(BlockHeader *block)
{
    freeBlockInfo *fInfo = (freeBlockInfo *)((char *)block + sizeof(BlockHeader));
    if (!fInfo->next && !fInfo->prev)
    {
        freeList->sizes[block->size].size = 0;
        freeList->sizes[block->size].head = NULL;
        return;
    }
    if (!fInfo->next && fInfo->prev)
    {
        freeList->sizes[block->size].head = fInfo->prev;
        fInfo->prev->next = NULL;
        return;
    }
    if (fInfo->next && !fInfo->prev)
    {
        fInfo->next->prev = NULL;
        return;
    }
    if (fInfo->next && fInfo->prev)
    {
        fInfo->next->prev = fInfo->prev;
        fInfo->prev->next = fInfo->next;
        return;
    }
}

// need:
//  pool and arena allocator, creator and destroyer
//  thread safety
//  diff arenas for big obejcts
// make pointing counter for my valgrind alt