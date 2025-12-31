#ifndef FS_SIM_H
#define FS_SIM_H

#include "superblock.h"
#include <stdint.h>

#define MAX_ARGS 2

typedef struct {
  char cmd;
  int num_arg;
  char str_arg[BLOCK_SIZE];
} fs_cmd_t;

int fs_cmd_parser(fs_cmd_t* fs_cmd, char* line);
void fs_cmd_handler(fs_cmd_t* fs_cmd);

#endif
