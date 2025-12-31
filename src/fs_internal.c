#include "fs_internal.h"
#include "superblock.h"

#include <complex.h>
#include <ctype.h>
#include <endian.h>
#include <inttypes.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/types.h>
#include <threads.h>

static char gl_buffer[BLOCK_SIZE];
static uint8_t gl_cwd = MAX_BLOCK_INDEX + 1;
static char gl_mnted_disk_name[256];
static superblock_t gl_sb;

static bool gl_is_mnted = false;

static int name_cmp(const char name1[MAX_NAME_LENGTH], const char name2[MAX_NAME_LENGTH]);
static int verify_fs(superblock_t* sb);
static int delete_inode_recursive(size_t inode_idx, FILE* disk_p);

int fs_mount(char *new_disk_name) {
  if (!new_disk_name || strlen(new_disk_name) > 256) return -1;

  FILE* disk_p = fopen(new_disk_name, "rb");
  if (!disk_p) {
    fprintf(stderr,
            "Error: Cannot find disk %s\n",
            new_disk_name);
    return -1;
  }

  // Load new disks superblock
  superblock_t unverif_sb;
  if (superblock_load(&unverif_sb, disk_p)) {
    fclose(disk_p);
    return -1;
  }

  // Verify new disk
  int err_code = verify_fs(&unverif_sb);
  if (err_code) {
    fprintf(stderr,
            "Error: File system in %s is inconsistent (error code: %d)\n",
            new_disk_name, err_code);
    fclose(disk_p);
    return -1;
  }

  // Mount new disk
  gl_sb = unverif_sb;
  strncpy(gl_mnted_disk_name, new_disk_name, sizeof(gl_mnted_disk_name) - 1);
  gl_mnted_disk_name[sizeof(gl_mnted_disk_name) - 1] = '\0';
  gl_cwd = MAX_BLOCK_INDEX + 1;
  gl_is_mnted = true;
  fclose(disk_p);
  return 0;
}

int fs_create(char name[MAX_NAME_LENGTH], size_t size) {
  if (!name) return -1;

  if (!gl_is_mnted) {
    fprintf(stderr,
            "Error: No file system is mounted\n");
    return -1;
  }

  inode_t* inode = NULL;
  size_t block_index = 0;

  // Get inode and check for name conflicts
  for (size_t i = 0; i < MAX_BLOCK_INDEX; ++i) {
    uint8_t parent_i = gl_sb.inodes[i].isdir_parent & 0x7F;
    bool is_used = (gl_sb.inodes[i].isused_size >> 7) & 1;

    if (!inode && !is_used) {
      inode = &gl_sb.inodes[i];
    }

    // Check if file/directory already exists in current directory
    if (is_used && parent_i == gl_cwd) {
      if (name_cmp(gl_sb.inodes[i].name, name) == 0) {
        fprintf(stderr,
                "Error: File or directory %s already exists\n",
                name);
        return -1;
      }
    }
  }

  // Check if superblock is full
  if (!inode) {
    fprintf(stderr,
            "Error: Superblock in disk %s is full, cannot create %s\n",
            gl_mnted_disk_name, name);
    return -1;
  }

  // Check if name is reserved
  if (strcmp(name, ".") == 0 || strcmp(name, "..") == 0) {
    fprintf(stderr,
            "Error: File or directory %s already exists\n",
            name);
    return -1;
  }

  // Check if there are contiguous free blocks that fit the file
  if (size > 0) {
    size_t contiguous_count = 0;
    bool found = false;

    for (size_t b = 1; b <= MAX_FILE_SIZE; ++b) {
      bool bit_set = (gl_sb.free_block_list[b / 8] >> (7 - (b % 8))) & 1;

      if (!bit_set) { // Block is free
        if (contiguous_count == 0) {
          block_index = b; // Mark start of contiguous region
        }
        ++contiguous_count;

        if (contiguous_count == size) {
          found = true;
          break;
        }
      } else {
        contiguous_count = 0; // Reset counter
      }
    }

    if (!found) {
      fprintf(stderr,
              "Error: Cannot allocate %zu blocks on %s\n",
              size, gl_mnted_disk_name);
      return -1;
    }
  }

  // Create the file/directory
  memcpy(inode->name, name, MAX_NAME_LENGTH);
  inode->start_block = (size > 0) ? block_index : 0;
  inode->isused_size = 0x80 | (size & 0x7F); // Set in-use bit and size

  // Set directory bit if size is 0, otherwise it's a file
  if (size == 0) {
    inode->isdir_parent = 0x80 | gl_cwd; // Directory
  } else {
    inode->isdir_parent = gl_cwd; // File
  }

  // Update free-space list
  for (size_t b = block_index; b < block_index + size; ++b) {
    gl_sb.free_block_list[b / 8] |= (1 << (7 - (b % 8)));
  }

  // Write superblock back to disk
  FILE* disk_p = fopen(gl_mnted_disk_name, "r+b");
  if (!disk_p) return -1;

  if (superblock_write(&gl_sb, disk_p)) {
    fclose(disk_p);
    return -1;
  }

  fclose(disk_p);
  return 0;
}

int fs_read(char name[MAX_NAME_LENGTH], size_t block_num) {
  if (!name) return -1;

  if (!gl_is_mnted) {
    fprintf(stderr,
            "Error: No file system is mounted\n");
    return -1;
  }

  // Find the file in current working directory
  inode_t* target_inode = NULL;

  for (size_t i = 0; i < MAX_BLOCK_INDEX; ++i) {
    uint8_t parent_i = gl_sb.inodes[i].isdir_parent & 0x7F;
    bool is_used = (gl_sb.inodes[i].isused_size >> 7) & 1;

    if (is_used && parent_i == gl_cwd) {
      if (name_cmp(gl_sb.inodes[i].name, name) == 0) {
        target_inode = &gl_sb.inodes[i];
        break;
      }
    }
  }

  // Check if file exists or if it's a directory
  if (!target_inode) {
    fprintf(stderr,
            "Error: File %s does not exist\n",
            name);
    return -1;
  }

  bool is_dir = (target_inode->isdir_parent >> 7) & 1;
  if (is_dir) {
    fprintf(stderr,
            "Error: File %s does not exist\n",
            name);
    return -1;
  }

  // Get file size and validate block_num
  uint8_t size = target_inode->isused_size & 0x7F;

  if (block_num >= size) {
    fprintf(stderr,
            "Error: %s does not have block %zu\n",
            name, block_num);
    return -1;
  }

  // Calculate the actual block on disk
  uint8_t start_block = target_inode->start_block;
  size_t actual_block = start_block + block_num;

  // Open disk and write the block
  FILE* disk_p = fopen(gl_mnted_disk_name, "r+b");
  if (!disk_p) return -1;

  // Seek to the block position
  if (fseek(disk_p, actual_block * BLOCK_SIZE, SEEK_SET) != 0) {
    fclose(disk_p);
    return -1;
  }

  // Read the blcok into the global buffer
  if (fread(gl_buffer, 1, BLOCK_SIZE, disk_p) != BLOCK_SIZE) {
    fclose(disk_p);
    return -1;
  }
  fclose(disk_p);
  return 0;
}

int fs_write(char name[MAX_NAME_LENGTH], size_t block_num) {
  if (!name) return -1;

  if (!gl_is_mnted) {
    fprintf(stderr,
            "Error: No file system is mounted\n");
    return -1;
  }

  // Find the file in current working directory
  inode_t* target_inode = NULL;

  for (size_t i = 0; i < MAX_BLOCK_INDEX; ++i) {
    uint8_t parent_i = gl_sb.inodes[i].isdir_parent & 0x7F;
    bool is_used = (gl_sb.inodes[i].isused_size >> 7) & 1;

    if (is_used && parent_i == gl_cwd) {
      if (name_cmp(gl_sb.inodes[i].name, name) == 0) {
        target_inode = &gl_sb.inodes[i];
        break;
      }
    }
  }

  // Check if file exists or if it's a directory
  if (!target_inode) {
    fprintf(stderr,
            "Error: File %s does not exist\n",
            name);
    return -1;
  }

  bool is_dir = (target_inode->isdir_parent >> 7) & 1;
  if (is_dir) {
    fprintf(stderr,
            "Error: File %s does not exist\n",
            name);
    return -1;
  }

  // Get file size and validate block_num
  uint8_t size = target_inode->isused_size & 0x7F;

  if (block_num >= size) {
    fprintf(stderr,
            "Error: %s does not have block %zu\n",
            name, block_num);
    return -1;
  }

  // Calculate the actual block on disk
  uint8_t start_block = target_inode->start_block;
  size_t actual_block = start_block + block_num;

  // Open disk and write the block
  FILE* disk_p = fopen(gl_mnted_disk_name, "r+b");
  if (!disk_p) return -1;

  // Seek to the block position
  if (fseek(disk_p, actual_block * BLOCK_SIZE, SEEK_SET) != 0) {
    fclose(disk_p);
    return -1;
  }

  // Write the buffer to the block
  if (fwrite(gl_buffer, 1, BLOCK_SIZE, disk_p) != BLOCK_SIZE) {
    fclose(disk_p);
    return -1;
  }

  fflush(disk_p);
  fclose(disk_p);
  return 0;
}

int fs_delete(char name[MAX_NAME_LENGTH]) {
  if (!name) return -1;

  if (!gl_is_mnted) {
    fprintf(stderr,
            "Error: No file system is mounted\n");
    return -1;
  }

  // Find the file or directory in current working directory
  inode_t* target_inode = NULL;
  size_t target_idx = 0;

  for (size_t i = 0; i < MAX_BLOCK_INDEX; ++i) {
    uint8_t parent_i = gl_sb.inodes[i].isdir_parent & 0x7F;
    bool is_used = (gl_sb.inodes[i].isused_size >> 7) & 1;

    if (is_used && parent_i == gl_cwd) {
      if (name_cmp(gl_sb.inodes[i].name, name) == 0) {
        target_inode = &gl_sb.inodes[i];
        target_idx = i;
        break;
      }
    }
  }

  // Check if file/directory exists
  if (!target_inode) {
    fprintf(stderr,
            "Error: File or directory %s does not exist\n",
            name);
    return -1;
  }

  // Open disk for reading and writing
  FILE* disk_p = fopen(gl_mnted_disk_name, "r+b");
  if (!disk_p) return -1;

  // Recursively delete the inode
  if (delete_inode_recursive(target_idx, disk_p) != 0) {
    fclose(disk_p);
    return -1;
  }

  // Write superblock back to disk
  if (superblock_write(&gl_sb, disk_p)) {
    fclose(disk_p);
    return -1;
  }

  fclose(disk_p);
  return 0;
}

int fs_buff(char buff[BLOCK_SIZE]) {
  if (!buff) return -1;

  if (!gl_is_mnted) {
    fprintf(stderr,
            "Error: No file system is mounted\n");
    return -1;
  }

  // Zero out the buffer first
  memset(gl_buffer, 0, BLOCK_SIZE);

  // Copy new data into buffer - but only copy string length, not full BLOCK_SIZE
  size_t len = strlen(buff);
  if (len > BLOCK_SIZE) {
    len = BLOCK_SIZE;
  }
  memcpy(gl_buffer, buff, len);

  return 0;
}

int fs_ls(void) {
  if (!gl_is_mnted) {
    fprintf(stderr,
            "Error: No file system is mounted\n");
    return -1;
  }

  // Count files/directories in current directory
  size_t count_cwd = 0;
  for (size_t i = 0; i < MAX_BLOCK_INDEX; ++i) {
    bool is_used = (gl_sb.inodes[i].isused_size >> 7) & 1;
    if (!is_used) continue;

    uint8_t parent_i = gl_sb.inodes[i].isdir_parent & 0x7F;
    if (parent_i == gl_cwd) {
      count_cwd++;
    }
  }

  // Add 2 for . and .. themselves
  count_cwd += 2;

  // Print . (current directory)
  printf("%-5s %3zu\n", ".", count_cwd);

  // Print .. (parent directory)
  if (gl_cwd == MAX_BLOCK_INDEX + 1) {
    // We're in root directory, so .. is also root with same count
    printf("%-5s %3zu\n", "..", count_cwd);
  } else {
    uint8_t parent_of_cwd = gl_sb.inodes[gl_cwd].isdir_parent & 0x7F;

    // Count items in the parent directory
    size_t count_parent = 0;
    for (size_t i = 0; i < MAX_BLOCK_INDEX; ++i) {
      bool is_used = (gl_sb.inodes[i].isused_size >> 7) & 1;
      if (!is_used) continue;

      uint8_t parent_i = gl_sb.inodes[i].isdir_parent & 0x7F;
      if (parent_i == parent_of_cwd) {
        count_parent++;
      }
    }
    // Add 2 for . and .. in the parent directory
    count_parent += 2;
    printf("%-5s %3zu\n", "..", count_parent);
  }

  // Print all files and directories in current directory, sorted by inode index
  for (size_t i = 0; i < MAX_BLOCK_INDEX; ++i) {
    bool is_used = (gl_sb.inodes[i].isused_size >> 7) & 1;
    if (!is_used) continue;

    uint8_t parent_i = gl_sb.inodes[i].isdir_parent & 0x7F;
    if (parent_i != gl_cwd) continue;

    // This inode is in the current directory
    bool is_dir = (gl_sb.inodes[i].isdir_parent >> 7) & 1;
    uint8_t size = gl_sb.inodes[i].isused_size & 0x7F;

    // Extract name (may not be null-terminated if exactly 5 chars)
    char name[MAX_NAME_LENGTH + 1];
    memcpy(name, gl_sb.inodes[i].name, MAX_NAME_LENGTH);
    name[MAX_NAME_LENGTH] = '\0';

    if (is_dir) {
      // Count children in this directory
      size_t num_children = 0;
      for (size_t j = 0; j < MAX_BLOCK_INDEX; ++j) {
        bool child_used = (gl_sb.inodes[j].isused_size >> 7) & 1;
        if (!child_used) continue;

        uint8_t child_parent = gl_sb.inodes[j].isdir_parent & 0x7F;
        if (child_parent == i) {
          num_children++;
        }
      }
      // Add 2 for . and .. in this directory
      num_children += 2;
      printf("%-5s %3zu\n", name, num_children);
    } else {
      // It's a file - size is in blocks, convert to KB
      printf("%-5s %3d KB\n", name, size);
    }
  }

  return 0;
}

int fs_defrag() {

  if (!gl_is_mnted) {
    fprintf(stderr,
            "Error: No file system is mounted\n");
    return -1;
  }

  FILE *disk_p = fopen(gl_mnted_disk_name, "r+b");
  if (!disk_p) {
    return -1;
  }

  typedef struct {
    size_t inode_idx;
    uint8_t start_block;
    uint8_t size;
  } file_info_t;

  // Gather all file inodes
  file_info_t files[MAX_BLOCK_INDEX];
  size_t file_count = 0;
  for (size_t i = 0; i < MAX_BLOCK_INDEX; ++i) {
    inode_t* inode = &gl_sb.inodes[i];
    bool is_used = (inode->isused_size >> 7) & 1;
    bool is_dir = (inode->isdir_parent >> 7) & 1;
    uint8_t size = inode->isused_size & 0x7F;

    if (is_used && !is_dir && size > 0) {
      files[file_count].inode_idx = i;
      files[file_count].start_block = inode->start_block;
      files[file_count].size = size;
      ++file_count;
    }
  }

  // Sort inodes
  for (size_t i = 0; i + 1 < file_count; ++i) {
    for (size_t j = i + 1; j < file_count; ++j) {
      if (files[j].start_block < files[i].start_block) {
        file_info_t tmp = files[i];
        files[i] = files[j];
        files[j] = tmp;
      }
    }
  }

  // Move files towards the beginning of the disk
  char block_buf[BLOCK_SIZE];
  uint8_t next_free_block = 1;

  for (size_t f = 0; f < file_count; ++f) {
    inode_t *inode = &gl_sb.inodes[files[f].inode_idx];
    uint8_t size = files[f].size;
    uint8_t old_start = files[f].start_block;
    uint8_t new_start = next_free_block;

    if (size == 0) {
      continue; // should not happen for files we collected, but harmless
    }

    if (old_start != new_start) {
      for (uint8_t k = 0; k < size; ++k) {
        uint8_t old_block = old_start + k;
        uint8_t new_block = new_start + k;

        // Read old block
        if (fseek(disk_p, (long)old_block * BLOCK_SIZE, SEEK_SET) != 0) {
          fclose(disk_p);
          return -1;
        }
        if (fread(block_buf, 1, BLOCK_SIZE, disk_p) != BLOCK_SIZE) {
          fclose(disk_p);
          return -1;
        }

        // Write to new block
        if (fseek(disk_p, (long)new_block * BLOCK_SIZE, SEEK_SET) != 0) {
          fclose(disk_p);
          return -1;
        }
        if (fwrite(block_buf, 1, BLOCK_SIZE, disk_p) != BLOCK_SIZE) {
          fclose(disk_p);
          return -1;
        }

        // Zero out the old block
        memset(block_buf, 0, BLOCK_SIZE);
        if (fseek(disk_p, (long)old_block * BLOCK_SIZE, SEEK_SET) != 0) {
          fclose(disk_p);
          return -1;
        }
        if (fwrite(block_buf, 1, BLOCK_SIZE, disk_p) != BLOCK_SIZE) {
          fclose(disk_p);
          return -1;
        }
      }

      // Update inode to new start block
      inode->start_block = new_start;
    }

    next_free_block = new_start + size;
  }

  // Rebuild free-space list
  memset(gl_sb.free_block_list, 0, FREE_LIST_SIZE);

  // Superblock (0) is always used
  gl_sb.free_block_list[0] |= (1 << 7);

  // Blocks 1 -> next_free_block are now used
  for (size_t b = 1; b <= MAX_FILE_SIZE; ++b) {
    if (b < next_free_block) {
      gl_sb.free_block_list[b / 8] |= (1 << (7 - (b % 8 )));
    }
  }

  // Write updated superblock to disk
  if (superblock_write(&gl_sb, disk_p)) {
    fclose(disk_p);
    return -1;
  }

  fclose(disk_p);
  return 0;
}

int fs_cd(char name[MAX_NAME_LENGTH]) {
  if (!name) return -1;

  if (!gl_is_mnted) {
    fprintf(stderr,
            "Error: No file system is mounted\n");
    return -1;
  }

  // "." stay where you are
  if (strcmp(name, ".") == 0) {
    return 0;
  }

  // ".." go to parent directory
  if (strcmp(name, "..") == 0) {
    if (gl_cwd == MAX_BLOCK_INDEX + 1) {
      return 0; // No parent for root directory
    }

    inode_t* cwd_inode = &gl_sb.inodes[gl_cwd];
    uint8_t parent_i = cwd_inode->isdir_parent & 0x7F;
    gl_cwd = parent_i;
    return 0;
  }

  // Normal directory name in current directory
  inode_t *target_inode = NULL;
  size_t target_idx = 0;

  for (size_t i = 0; i < MAX_BLOCK_INDEX; ++i) {
    bool is_used = (gl_sb.inodes[i].isused_size >> 7) & 1;
    if (!is_used) continue;

    uint8_t parent_i = gl_sb.inodes[i].isdir_parent & 0x7F;
    if (parent_i != gl_cwd) continue;

    if (name_cmp(gl_sb.inodes[i].name, name) == 0) {
      target_inode = &gl_sb.inodes[i];
      target_idx = i;
      break;
    }
  }

  // Directory not found in cwd
  if (!target_inode) {
    fprintf(stderr,
            "Error: Directory %s does not exist\n",
            name);
    return -1;
  }

  // Check if it is a file or directory
  bool is_dir = (target_inode->isdir_parent >> 7) & 1;
  if (!is_dir) {
    fprintf(stderr,
            "Error: Directory %s does not exist\n",
            name);
    return -1;
  }

  gl_cwd = (uint8_t)target_idx;
  return 0;
}

// Case-insensitive comparison for names (up to MAX_NAME_LENGTH bytes)
static int name_cmp(const char name1[MAX_NAME_LENGTH], const char name2[MAX_NAME_LENGTH]) {
  for (int i = 0; i < MAX_NAME_LENGTH; ++i) {
    char c1 = tolower((unsigned char)name1[i]);
    char c2 = tolower((unsigned char)name2[i]);

    // If both are null, strings are equal
    if (c1 == '\0' && c2 == '\0') return 0;

    // If one is null and other isn't, they're different
    if (c1 == '\0' || c2 == '\0') return 1;

    // If characters differ, they're different
    if (c1 != c2) return 1;
  }
  return 0;
}

static int verify_fs(superblock_t* sb) {
  int err_code = 0;
  size_t block_owner[MAX_FILE_SIZE + 1] = {0}; // Initialize properly

  for (size_t i = 0; i < MAX_BLOCK_INDEX; ++i) {
    inode_t* inode = &sb->inodes[i];
    bool is_used = (inode->isused_size >> 7) & 1;
    bool is_dir = (inode->isdir_parent >> 7) & 1;
    uint8_t size = inode->isused_size & 0x7F; // lower 7 bits
    uint8_t start_block = inode->start_block;
    uint8_t last_block = inode->start_block + size - 1;
    uint8_t parent_i = inode->isdir_parent & 0x7F;

    /********************* Error Check #1 *********************
     * If the state of an inode is free, then all bits in this
     *  inode must be zero. Otherwise, the name attribute stored
     * in the inode must start with a nonzero byte.
     */
    if (err_code == 0) {
      if (!is_used) {
        // Not in-use inode: check for nonzero characters
        bool any_nonzero = false;
        for (int k = 0; k < MAX_NAME_LENGTH; ++k) {
          if (inode->name[k] != 0) {
            any_nonzero = true;
            break;
          }
        }
        if (any_nonzero ||
            inode->start_block != 0 ||
            inode->isused_size != 0 ||
            inode->isdir_parent != 0) {
          err_code = 1;
        }
      } else {
        // In-use inode: name[0] must be nonzero
        if (inode->name[0] == 0) {
          err_code = 1;
        }
      }
    }

    /********************* Error Check #2 *********************
     * The start block of every inode that is in use and
     * pertains to a file (i.e. when the isdir bit is not set)
     * must have a value between 1 and 127 inclusive. Moreover,
     * the size of every inode that is in use and pertains to a
     * file must be such that its last block is also between 1
     * and 127.
     */
    if (err_code == 0 && is_used && !is_dir) {
      if (start_block < 1 || start_block > MAX_FILE_SIZE) {
        err_code = 2;
      } else if (size < 1 || size > MAX_FILE_SIZE) {
        err_code = 2;
      } else if (last_block < 1 || last_block > MAX_FILE_SIZE) {
        err_code = 2;
      }
    }

    /********************* Error Check #3 *********************
     * The size and start block of an inode pertaining to a
     * directory (i.e. the directory bit is set) must be zero.
     */
    if (err_code == 0 && is_dir) {
      if (size != 0 || start_block != 0) {
        err_code = 3;
      }
    }

    /********************* Error Check #4 *********************
     * For every inode that is in use, the index of its parent
     * inode cannot be the same as its own index and cannot be
     * 126. Moreover, if the index of the parent inode is between
     * 0 and 125 inclusive, then the parent inode must be in use
     * and marked as a directory.
     */
    if (err_code == 0 && is_used) {
      if (parent_i == i || parent_i == MAX_BLOCK_INDEX) {
        err_code = 4;
      } else if (parent_i < MAX_BLOCK_INDEX) {
        inode_t* parent = &sb->inodes[parent_i];
        bool p_used = (parent->isused_size >> 7) & 1;
        bool p_dir = (parent->isdir_parent >> 7) & 1;
        if (!p_used || !p_dir) {
          err_code = 4;
        }
      }
    }

    /********************* Error Check #5 *********************
     * The name of every file/directory must be unique in each
     * directory (names do not need to be unique across the
     * entire file system).
     */
    if (err_code == 0 && is_used) {
      for (size_t j = i + 1; j < MAX_BLOCK_INDEX; ++j) {
        inode_t* inode_j = &sb->inodes[j];
        bool used_j = (inode_j->isused_size >> 7) & 1;
        if (!used_j) continue;

        uint8_t parent_j = inode_j->isdir_parent & 0x7F;
        if (parent_i == parent_j) {
          // Same directory; names must be unqiue
          if (name_cmp(inode->name, inode_j->name) == 0) {
            err_code = 5;
            break;
          }
        }
      }
    }

    /********************* Error Check #6 (first-half) *********************
     * Blocks that are marked free in the free-space list cannot
     * be allocated to any file. Similarly, blocks that are marked
     * in use in the free-space list must be allocated to exactly
     * one file.
     */
     if (err_code == 0 && is_used && !is_dir) {
       // Mark which blocks are owned by which file
       for (size_t b = start_block; b <= last_block; ++b) {
         bool bit_set = (sb->free_block_list[b / 8] >> (7 - (b % 8))) & 1;

         // Block marked as free, but allocated to a file
         if (!bit_set) {
           err_code = 6;
           break;
         }

         // Block must be owned by exactly 1 file
         if (block_owner[b] != 0) {
           err_code = 6;
           break;
         }
         block_owner[b] = 1;
       }
     }

     // If we found an error in checks 1-5, return immediately
     if (err_code > 0 && err_code < 6) {
       return err_code;
     }
  }

  /********************* Error Check #6 (second-half) *********************/
  if (err_code == 0) {
    // Reconstruct what the free block list should be based on block ownership
    uint8_t expected_free_list[FREE_LIST_SIZE] = {0};

    // Set bit 0 (superblock is always used)
    expected_free_list[0] |= (1 << 7);

    // Set bits for blocks 1-127 based on ownership
    for (size_t b = 1; b <= MAX_FILE_SIZE; ++b) {
      if (block_owner[b] != 0) {
        expected_free_list[b / 8] |= (1 << (7 - (b % 8)));
      }
    }

    // Compare the expected free list with actual free list
    if (memcmp(expected_free_list, sb->free_block_list, FREE_LIST_SIZE) != 0) {
      err_code = 6;
    }
  }

  return err_code;
}

static int delete_inode_recursive(size_t inode_idx, FILE* disk_p) {
  inode_t* inode = &gl_sb.inodes[inode_idx];
  bool is_dir = (inode->isdir_parent >> 7) & 1;
  uint8_t size = inode->isused_size & 0x7F;
  uint8_t start_block = inode->start_block;

  if (is_dir) {
    // Recursively delete all children
    for (size_t i = 0; i < MAX_BLOCK_INDEX; ++i) {
      bool is_used = (gl_sb.inodes[i].isused_size >> 7) & 1;
      if (!is_used) continue;

      uint8_t parent_i = gl_sb.inodes[i].isdir_parent & 0x7F;
      if (parent_i == inode_idx) {
        if (delete_inode_recursive(i, disk_p) != 0) {
          return -1;
        }
      }
    }
  } else {
    // For files zero out data blocks
    for (size_t b = start_block; b < start_block + size; ++b) {
      // Seek to the block
      if (fseek(disk_p, b * BLOCK_SIZE, SEEK_SET) != 0) {
        return -1;
      }

      // Write zeros to the block
      char zero_block[BLOCK_SIZE] = {0};
      if (fwrite(zero_block, 1, BLOCK_SIZE, disk_p) != BLOCK_SIZE) {
        return -1;
      }

      // Clear the bit in free-space list
      gl_sb.free_block_list[b / 8] &= ~(1 << (7 - (b % 8)));
    }
  }

  // Zero out the inode
  memset(inode->name, 0, MAX_NAME_LENGTH);
  inode->start_block = 0;
  inode->isused_size = 0;
  inode->isdir_parent = 0;

  return 0;
}
