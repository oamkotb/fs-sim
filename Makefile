# compiler and flags
CC      := gcc
CFLAGS  := -Wall -Wextra -Iinclude -g -MMD -MP
LDFLAGS :=
LDLIBS  :=

# directories
src_dir   := src
build_dir := build

# source files
src := $(wildcard $(src_dir)/*.c)

# object & dep files
obj  := $(patsubst $(src_dir)/%.c,$(build_dir)/%.o,$(src))
deps := $(obj:.o=.d)

# target executable (assignment requires 'fs')
target := fs_sim

# default target builds fs
all: $(target)

# required explicit object targets (declared so they’re known targets)
$(obj):

$(build_dir)/%.o: $(src_dir)/%.c | $(build_dir)
	$(CC) $(CFLAGS) -c $< -o $@

# fs target — links everything
$(target): $(obj)
	$(CC) $(LDFLAGS) -o $@ $^ $(LDLIBS)

# build directory
$(build_dir):
	mkdir -p $(build_dir)

# compile target — compiles only
compile: $(obj)

# clean target — remove objects + executable
clean:
	rm -rf $(build_dir) $(target)

# optional rebuild target
rebuild: clean all

-include $(deps)

.PHONY: all compile clean rebuild
