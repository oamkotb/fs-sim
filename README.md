# File System Simulator

A C-based simulation of a file system that operates on a virtual disk (a binary file). This project implements a hierarchical file system with support for files, directories, contiguous allocation, and consistency checking.

## Overview

The simulator treats a standard binary file as a "disk". It manages this disk using a Superblock and Inode structure. The program accepts a script file containing a sequence of commands to perform operations such as mounting disks, creating files, reading/writing data, and defragmenting the system.

## Features

* **Virtual Disk Management:** Mounts external binary files as disks.
* **Hierarchical Structure:** Supports directories and sub-directories (recursive navigation).
* **File Operations:** Create, Delete (recursive), Read, and Write.
* **Buffer System:** A global internal buffer is used for all read/write operations.
* **Memory Management:** Contiguous block allocation strategy.
* **Defragmentation:** Includes an optimizer (`O` command) to compact files and reclaim fragmented free space.
* **Integrity Checking:** Automatically verifies file system consistency upon mounting (checking for orphaned blocks, invalid inodes, name conflicts, etc.).

## Build Instructions

The project includes a `Makefile` for easy compilation.

**Prerequisites:**
* GCC Compiler
* Make

**To build the executable:**
```bash
make
```

The resulting executable will be named `fs_sim`.

To clean build artifacts:
```bash
make clean
```

## Usage
The program takes one or more input files as command-line arguments. These input files should contain a list of commands (one per line).
```bash
./fs_sim <command_file_1> [command_file_2 ...]
```

### Example Input File
```
M disk1.bin
C mydir 0
Y mydir
B Hello World
C file1.txt 1
W file1.txt 0
L
```

# Command Reference
| Command | Syntax                | Description |
|--------:|-----------------------|-------------|
| M | `M <disk_name>` | **Mount**: Loads the specified binary file as the current disk. Performs consistency checks immediately. |
| C | `C <name> <size>` | **Create**: Creates a file with the given `<size>` (in blocks). If `<size>` is `0`, a directory is created. |
| D | `D <name>` | **Delete**: Deletes a file or directory. If a directory is targeted, it performs a recursive delete. |
| R | `R <name> <block>` | **Read**: Reads the specified `<block>` index of the file `<name>` into the internal global buffer. |
| W | `W <name> <block>` | **Write**: Writes the data currently in the global buffer to the specified `<block>` index of file `<name>`. |
| B | `B <data>` | **Buffer**: Updates the internal global buffer with the provided text string. |
| Y | `Y <name>` | **Change Directory**: Moves the current working directory to `<name>`. Use `..` to move up. |
| L | `L` | **List**: Lists all files and sub-directories in the current working directory, including sizes. |
| O | `O` | **Optimize**: Runs the defragmentation process to move files to the beginning of the disk and consolidate free space. |
