#include "fs_cmd.h"

#include <stdio.h>
#include <string.h>
#include <ctype.h>

#include "fs_internal.h"
#include "superblock.h"

/**
 * Return values:
 *  0 - Successfully parsed the line to file system command
 * -1 - Failed to parse because:
 *        1. Command is not recognized.
 *        2. Wrong number of arguments are passed to a command.
 *        3. There are unexpected arguments passed to a command:
 *              a. Length of the file/directory name > 5
 *              b. File/directory name is not alphanumeric
 *              c. Number of characters to load in the buffer > 1024
 *              d. File size is greater than 127 or less than 0
 *              e. Index of the file data block is greater than 126 or less than 0
 *        4. Invalid fs_cmd or line passed as arguments.
 */
int fs_cmd_parser(fs_cmd_t* fs_cmd, char* line) {
  if (!fs_cmd || !line) return -1;

  // Initialize str_arg to zeros to ensure proper zero-padding of names
  memset(fs_cmd->str_arg, 0, sizeof(fs_cmd->str_arg));

  fs_cmd->cmd = line[0];

  // Empty / newline line is invalid so just ignore them
  if (fs_cmd->cmd == '\0' || fs_cmd->cmd == '\n') return 0;

  char* args = line + 1;  // everything after the command char

  switch (fs_cmd->cmd) {
    case 'C': // C <file name> <file size>
    case 'R': // R <file name> <block number>
    case 'W': { // W <file name> <block number>
      char name_buf[128];
      int num;
      char extra;

      if (sscanf(args, " %127s %d %c", name_buf, &num, &extra) != 2) {
        return -1;
      }

      size_t len = strlen(name_buf);
      if (len == 0 || len > MAX_NAME_LENGTH) {
        return -1;
      }

      // alphanumeric + lowercase
      for (size_t i = 0; i < len; ++i) {
        if (!isalnum((unsigned char)name_buf[i]) &&
            (strcmp(name_buf, ".") != 0 &&
            strcmp(name_buf, "..") != 0)) {
          return -1;
        }
      }

      // range checks differ by command
      if (fs_cmd->cmd == 'C') {
        // file size [0, MAX_FILE_SIZE]
        if (num < 0 || num > MAX_FILE_SIZE) return -1;
      } else {
        // block number [0, MAX_BLOCK_INDEX]
        if (num < 0 || num > MAX_BLOCK_INDEX) return -1;
      }

      strcpy(fs_cmd->str_arg, name_buf);
      fs_cmd->num_arg = num;
      break;
    }

    case 'M': { // M <disk name>
      char name_buf[128];
      char extra;

      if (sscanf(args, " %127s %c", name_buf, &extra) != 1) {
        return -1;
      }

      strcpy(fs_cmd->str_arg, name_buf);
      break;
    }

    case 'D': // D <file name>
    case 'Y': { // Y <directory name>
      char name_buf[128];
      char extra;

      // Exactly one token, no extras
      if (sscanf(args, " %127s %c", name_buf, &extra) != 1) {
        return -1;
      }

      size_t len = strlen(name_buf);
      if (len == 0 || len > MAX_NAME_LENGTH) return -1;

      if (fs_cmd->cmd == 'Y' &&
          (strcmp(name_buf, ".") == 0 || strcmp(name_buf, "..") == 0)) {
        // Special cases: "." and ".." are allowed as directory names
      } else {
        // Enforce alphanumeric
        for (size_t i = 0; i < len; ++i) {
          if (!isalnum((unsigned char)name_buf[i])) {
            return -1;  // invalid name => Command Error
          }
        }
      }

      strcpy(fs_cmd->str_arg, name_buf);
      break;
    }

    case 'B': { // B <new buffer characters>
      char *p = args;

      // Check if there's at least something after 'B'
      // Skip one separator space/tab if present
      if (*p == ' ' || *p == '\t') {
        ++p;
      } else if (*p != '\0' && *p != '\n') {
        // No separator and not end of line = invalid
        return -1;
      }

      // Strip trailing newline
      size_t len = strlen(p);
      if (len > 0 && p[len - 1] == '\n') {
        p[--len] = '\0';
      }

      // Check that buffer size is valid
      if (len > BLOCK_SIZE) return -1;

      // If we only have the command 'B' with nothing after it, fail
      // This is detected when args points to '\0' or '\n' directly
      if (args[0] == '\0' || args[0] == '\n') {
        return -1;
      }

      // Copy content and zero-pad the rest
      memcpy(fs_cmd->str_arg, p, len);
      if (len < BLOCK_SIZE) {
        memset(fs_cmd->str_arg + len, 0, BLOCK_SIZE - len);
      }
      break;
    }
    case 'L': // L
    case 'O': { // O
      // Must have no arguments other than whitespace
      const char *p = args;
      while (*p) {
        if (!isspace((unsigned char)*p)) {
          return -1;
        }
        ++p;
      }
      break;
    }

    default:
      return -1;
  }
  return 0;
}

void fs_cmd_handler(fs_cmd_t* fs_cmd) {
  if (!fs_cmd) return;

  switch (fs_cmd->cmd) {
    case 'M':
      fs_mount(fs_cmd->str_arg);
      break;
    case 'C':
      fs_create(fs_cmd->str_arg, fs_cmd->num_arg);
      break;
    case 'D':
      fs_delete(fs_cmd->str_arg);
      break;
    case 'R':
      fs_read(fs_cmd->str_arg, fs_cmd->num_arg);
      break;
    case 'W':
      fs_write(fs_cmd->str_arg, fs_cmd->num_arg);
      break;
    case 'B':
      fs_buff(fs_cmd->str_arg);
      break;
    case 'L':
      fs_ls();
      break;
    case 'O':
      fs_defrag();
      break;
    case 'Y':
      fs_cd(fs_cmd->str_arg);
      break;
    default:
      break;
  }
}
