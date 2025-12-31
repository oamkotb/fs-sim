#include <stdio.h>
#include <string.h>

#include "fs_cmd.h"

#define MAX_LINE_LENGTH 256

int main(int argc, char** argv) {
  for (int i = 1; i < argc; ++i) {
    // Open command file
    FILE* fp;
    fp = fopen(argv[i], "r");
    if (!fp) {
      perror("Error opening file");
      return -1;
    }

    // Parse and run commands
    char line[MAX_LINE_LENGTH];
    size_t line_num = 1;
    while(fgets(line, MAX_LINE_LENGTH, fp)) {
      size_t len = strlen(line);
      if (len && (line)[len-1] == '\n') {
        line[len-1] = '\0';
      }

      // Parse file system command
      fs_cmd_t fs_cmd;
      if (fs_cmd_parser(&fs_cmd, line)) {
        fprintf(stderr, "Command Error: %s, %zu\n", argv[i], line_num);
        ++line_num;
        continue;
      }
      fs_cmd_handler(&fs_cmd);
      ++line_num;
    }
    fclose(fp);
  }
  return 0;
}
