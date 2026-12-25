CC      = gcc
CFLAGS  = -std=c11 -Wall -Wextra -O2
BIN     = bin
LIB     = src/pow2.c src/buddy.c src/util.c
HDR     = src/allocator.h src/util.h

all: $(BIN)/demo.exe $(BIN)/test.exe $(BIN)/bench.exe

$(BIN)/%.exe: src/%.c $(LIB) $(HDR) | $(BIN)
	$(CC) $(CFLAGS) -o $@ $< $(LIB)

# папка создаётся, только если её ещё нет (иначе make -B падает)
$(BIN):
	$(if $(wildcard $(BIN)),,mkdir $(BIN))

test: $(BIN)/test.exe
	$(BIN)\test.exe

# 5 запусков, таблицы в results\run1..run5
bench: $(BIN)/bench.exe
	powershell -ExecutionPolicy Bypass -File bench.ps1

clean:
	-del /q $(BIN)\*.exe

.PHONY: all test bench clean
