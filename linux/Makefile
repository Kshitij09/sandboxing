CC     = gcc
CFLAGS = -std=gnu23 -Og -g3 -Wall -Werror -Wextra -Wshadow -Wformat=2 -Wnull-dereference -Wwrite-strings -fsanitize=address,undefined
OUT    = out
BIN    = $(OUT)/linux-sandbox

all: $(BIN)

# Any out/<name> from <name>.c, e.g. `make out/scratch`
$(OUT)/%: %.c Makefile | $(OUT)
	$(CC) $(CFLAGS) -o $@ $<

$(OUT):
	mkdir -p $@

# Named aliases so IDEs (which don't list pattern rules) can pick them as targets
linux-sandbox: $(BIN)
scratch: $(OUT)/scratch

run: $(BIN)
	./$(BIN)

test: $(BIN)
	./tests/run.sh $(BIN)

# strace linux-sandbox and its children. LeakSanitizer can't run under ptrace, so
# leak checks are off here (the rest of ASan stays on).
#   make trace ARGS="sh -c 'exit 3'" STRACE_FLAGS="-e trace=execve,exit_group"
trace: $(BIN)
	ASAN_OPTIONS=detect_leaks=0 strace -f $(STRACE_FLAGS) ./$(BIN) $(ARGS)

clean:
	rm -rf $(OUT)

.PHONY: all run test trace clean linux-sandbox scratch
