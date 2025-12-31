#ifndef SUPERBLOCK_H
#define SUPERBLOCK_H

#include <stdint.h>
#include <stdio.h>

#define MAX_NAME_LENGTH 5
#define FREE_LIST_SIZE  16 // 128 bits -> 16 bytes
#define BLOCK_SIZE      1024
#define MAX_FILE_SIZE   127
#define MAX_BLOCK_INDEX 126

typedef struct {
  char name[MAX_NAME_LENGTH];
  uint8_t isused_size;
  uint8_t start_block;
  uint8_t isdir_parent;
} inode_t;

typedef struct {
  uint8_t free_block_list[FREE_LIST_SIZE]; // 16 bytes -> 16 bytes
  inode_t inodes[MAX_BLOCK_INDEX];         // 126 * 8 = 1008 bytes
} superblock_t;

int superblock_load(superblock_t* sb, FILE* fp);
int superblock_write(superblock_t* sb, FILE* fp);

#endif
