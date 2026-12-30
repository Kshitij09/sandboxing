CC     = gcc
CFLAGS = -std=gnu23 -Og -g3 -Wall -Werror -Wextra -Wshadow -Wformat=2 -Wformat-signedness -Wnull-dereference -Wwrite-strings -fsanitize=address,undefined
OUT    = out
BIN    = $(OUT)/linux-sandbox
STEPS  = $(basename $(notdir $(wildcard steps/*.c)))

all: $(BIN)

# Any out/<name> from <name>.c, e.g. `make out/scratch`
$(OUT)/%: %.c Makefile | $(OUT)
	$(CC) $(CFLAGS) -o $@ $<

# Snapshots of earlier steps, e.g. `make 01-exec`
$(OUT)/%: steps/%.c Makefile | $(OUT)
	$(CC) $(CFLAGS) -o $@ $<

$(STEPS): %: $(OUT)/%

$(OUT):
	mkdir -p $@

# Named aliases so IDEs (which don't list pattern rules) can pick them as targets
linux-sandbox: $(BIN)
scratch: $(OUT)/scratch

run: $(BIN)
	./$(BIN)

test: $(BIN)
	./tests/run.sh $(BIN)

# Attack the sandbox and report what got through. Attacks listed in MUST_BLOCK
# fail the run if they succeed: add to it as the sandbox learns to stop them.
MUST_BLOCK =
probe: $(BIN)
	python3 ../probes/escape.py --must-block "$(MUST_BLOCK)" -- ./$(BIN)

# strace linux-sandbox and its children. LeakSanitizer can't run under ptrace, so
# leak checks are off here (the rest of ASan stays on).
#   make trace ARGS="sh -c 'exit 3'" STRACE_FLAGS="-e trace=execve,exit_group"
trace: $(BIN)
	ASAN_OPTIONS=detect_leaks=0 strace -f $(STRACE_FLAGS) ./$(BIN) $(ARGS)

clean:
	rm -rf $(OUT)

.PHONY: all run test probe trace clean linux-sandbox scratch $(STEPS)
