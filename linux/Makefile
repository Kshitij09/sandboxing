CC     = gcc
CFLAGS = -std=gnu23 -Og -g3 -Wall -Werror -Wextra -Wshadow -Wformat=2 -Wformat-signedness -Wmissing-prototypes -Wnull-dereference -Wwrite-strings -fsanitize=address,undefined
OUT    = out
BIN    = $(OUT)/linux-sandbox
# Source files that make up the program. Add new ones here.
SRCS   = linux-sandbox.c errors.c files.c latch.c
OBJS   = $(SRCS:%.c=$(OUT)/%.o)
# Snapshots of earlier steps: a single file, or a directory with every source.
STEP_FILES = $(basename $(notdir $(wildcard steps/*.c)))
STEP_DIRS  = $(notdir $(patsubst %/,%,$(wildcard steps/*/)))
STEPS      = $(sort $(STEP_FILES) $(STEP_DIRS))

all: $(BIN)

# Compile each source file on its own, then link them into the program.
$(BIN): $(OBJS)
	$(CC) $(CFLAGS) -o $@ $^

# -MMD writes the headers each file includes to out/<name>.d (loaded at the end),
# so editing a header rebuilds the files that use it. -MP avoids an error when a
# header is deleted.
$(OUT)/%.o: %.c Makefile | $(OUT)
	$(CC) $(CFLAGS) -MMD -MP -c -o $@ $<

# Any out/<name> from <name>.c, e.g. `make out/scratch`
$(OUT)/%: %.c Makefile | $(OUT)
	$(CC) $(CFLAGS) -o $@ $<

# Snapshots of earlier steps, e.g. `make 01-exec`
$(OUT)/%: steps/%.c Makefile | $(OUT)
	$(CC) $(CFLAGS) -o $@ $<

# The second expansion lets the prerequisites use $$*, the step's name, to list
# the files in its directory.
.SECONDEXPANSION:
$(STEP_DIRS:%=$(OUT)/%): $(OUT)/%: $$(wildcard steps/$$*/*.[ch]) Makefile | $(OUT)
	$(CC) $(CFLAGS) -o $@ $(filter %.c,$^)

$(STEPS): %: $(OUT)/%

$(OUT):
	mkdir -p $@

# Named aliases so IDEs (which don't list pattern rules) can pick them as targets
linux-sandbox: $(BIN)
scratch: $(OUT)/scratch

run: $(BIN)
	./$(BIN)

test: $(BIN)
	python3 tests/test_sandbox.py $(BIN) -v

# Attack the sandbox and report what got through. Attacks listed in MUST_BLOCK
# fail the run if they succeed: add to it as the sandbox learns to stop them.
MUST_BLOCK = see,signal,leftover
probe: $(BIN)
	python3 ../probes/escape.py --must-block "$(MUST_BLOCK)" -- ./$(BIN)

# strace linux-sandbox and its children. LeakSanitizer can't run under ptrace, so
# leak checks are off here (the rest of ASan stays on).
#   make trace ARGS="sh -c 'exit 3'" STRACE_FLAGS="-e trace=execve,exit_group"
trace: $(BIN)
	ASAN_OPTIONS=detect_leaks=0 strace -f $(STRACE_FLAGS) ./$(BIN) $(ARGS)

clean:
	rm -rf $(OUT)

-include $(OBJS:.o=.d)

.PHONY: all run test probe trace clean linux-sandbox scratch $(STEPS)
