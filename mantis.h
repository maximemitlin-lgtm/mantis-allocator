#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <limits.h>
#include <string.h>
#include <stddef.h>
#include <signal.h>
#include <unistd.h>
#include <dirent.h>
#include <sys/stat.h>
#include <time.h>
#include <stdint.h>
#include <assert.h>
#include <stdbool.h>
#include <ctype.h>

#ifndef MANTIS_H
#define MANTIS_H

typedef struct
{
    int size;
    int occupied;
} Slot;

typedef struct
{
    int capacity;
    int size;
    Slot *data;
} OccList;

typedef struct
{
    void *head;
    int size;
} freeSlot;

typedef struct
{
    int capacity;
    int size;
    freeSlot *sizes;
} FreeList;

typedef struct
{
    unsigned short prev;
    unsigned short size;
    // int prev;
    // int size;
} BlockHeader;

typedef struct freeBlockInfo
{
    struct freeBlockInfo *prev;
    struct freeBlockInfo *next;
} freeBlockInfo;

extern OccList *occList;
extern FreeList *freeList;

void *mantalloc(int size);
void mantfree(void *pointer);
int getSize(int size);
OccList *occList_create(int capacity);
short OccList_set(OccList *m, int required_size);
void occlist_rehash(OccList *m);
void outOfOcclist(BlockHeader *block);
FreeList *freelist_create(int capacity);
FreeList *freelist_rehash(FreeList *m);
void *allocFromFreeList(FreeList *m, int required_size);
short free_list_set(int size, void *head);
void freeListBlockSetParams(void *NewHead, void *PrevHead);
void absorbIntoPool(BlockHeader *block);
BlockHeader *joinTwoBlocks(BlockHeader *first, BlockHeader *second);
BlockHeader *joinThreeBlocks(BlockHeader *first, BlockHeader *second, BlockHeader *third);
void removeFromFreeList(BlockHeader *block);

#endif
