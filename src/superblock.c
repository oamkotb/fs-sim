#include "superblock.h"
#include <stdio.h>

int superblock_load(superblock_t* sb, FILE* fp) {
  if (!sb || !fp) return -1;

  // make sure we're at the start of the superblock
  if (fseek(fp, 0, SEEK_SET) != 0) {
    return -1;
  }

  // read free-space list (16 bytes)
  if (fread(sb->free_block_list, 1, FREE_LIST_SIZE, fp) != FREE_LIST_SIZE) {
    return -1;
  }

  // read all inodes (126 * 8 bytes)
  if (fread(sb->inodes, sizeof(inode_t), MAX_BLOCK_INDEX, fp) != MAX_BLOCK_INDEX) {
    return -1;
  }

  return 0;
}

int superblock_write(superblock_t* sb, FILE* fp) {
  if (!sb || !fp) return -1;

  // make sure we're at the start of the superblock
  if (fseek(fp, 0, SEEK_SET) != 0) {
    return -1;
  }

  // write free-space list (16 bytes)
  if (fwrite(sb->free_block_list, 1, FREE_LIST_SIZE, fp) != FREE_LIST_SIZE) {
    return -1;
  }

  // write all inodes (126 * 8 bytes)
  if (fwrite(sb->inodes, sizeof(inode_t), MAX_BLOCK_INDEX, fp) != MAX_BLOCK_INDEX) {
    return -1;
  }

  // flush to ensure data is written to disk
  if (fflush(fp) != 0) {
    return -1;
  }

  return 0;
}
