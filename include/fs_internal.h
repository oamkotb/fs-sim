#ifndef FS_INTERNAL_H
#define FS_INTERNAL_H

#include <stddef.h>
#include <stdint.h>

#include "superblock.h"

int fs_mount(char *new_disk_name);
int fs_create(char name[MAX_NAME_LENGTH], size_t size);
int fs_delete(char name[MAX_NAME_LENGTH]);
int fs_read(char name[MAX_NAME_LENGTH], size_t block_num);
int fs_write(char name[MAX_NAME_LENGTH], size_t block_num);
int fs_buff(char buff[BLOCK_SIZE]);
int fs_ls(void);
int fs_defrag(void);
int fs_cd(char name[5]);

#endif
