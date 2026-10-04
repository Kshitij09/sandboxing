CC     = gcc
CFLAGS = -std=gnu23 -Og -g3 -Wall -Werror -Wextra -Wshadow -Wformat=2 -Wnull-dereference -Wwrite-strings -fsanitize=address
OUT    = out
BIN    = $(OUT)/tinybox

all: $(BIN)

# Any out/<name> from <name>.c, e.g. `make out/scratch`
$(OUT)/%: %.c Makefile | $(OUT)
	$(CC) $(CFLAGS) -o $@ $<

$(OUT):
	mkdir -p $@

# Named aliases so IDEs (which don't list pattern rules) can pick them as targets
tinybox: $(BIN)
scratch: $(OUT)/scratch

run: $(BIN)
	./$(BIN)

clean:
	rm -rf $(OUT)

.PHONY: all run clean tinybox scratch
