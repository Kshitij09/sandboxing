CC     = gcc
CFLAGS = -std=gnu23 -Og -g3 -Wall -Werror -Wextra -Wshadow -Wformat=2 -Wnull-dereference
OUT    = out
BIN    = $(OUT)/tinybox

all: $(BIN)

$(BIN): tinybox.c | $(OUT)
	$(CC) $(CFLAGS) -o $@ $<

$(OUT):
	mkdir -p $@

run: $(BIN)
	./$(BIN)

clean:
	rm -rf $(OUT)

.PHONY: all run clean
