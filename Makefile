CC = clang
PYTHON ?= python3
BUILD ?= build
CFLAGS ?= -std=c17 -O2 -g -Wall -Wextra -Wpedantic -Werror
CPPFLAGS = -D_POSIX_C_SOURCE=200809L -Iinclude
LDFLAGS ?=
SOURCES = src/parser.c src/execute.c src/main.c

.PHONY: all debug test asan ubsan coverage demo clean
all: $(BUILD)/p100sh

$(BUILD):
	mkdir -p $@

$(BUILD)/p100sh: $(SOURCES) include/shell.h | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(SOURCES) $(LDFLAGS) -o $@

$(BUILD)/test_shell: tests/test_shell.c src/parser.c include/shell.h | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) tests/test_shell.c src/parser.c $(LDFLAGS) -o $@

$(BUILD)/test_helper: tests/helper.c | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) tests/helper.c $(LDFLAGS) -o $@

$(BUILD)/execute_faults.o: src/execute.c include/shell.h tests/faults.h | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -DP100_FAULT_WRAP -include tests/faults.h -c src/execute.c -o $@

$(BUILD)/test_execute: tests/test_execute.c tests/faults.c tests/faults.h src/parser.c $(BUILD)/execute_faults.o
	$(CC) $(CPPFLAGS) $(CFLAGS) tests/test_execute.c tests/faults.c src/parser.c $(BUILD)/execute_faults.o $(LDFLAGS) -o $@

debug:
	$(MAKE) BUILD=build/debug CFLAGS='-std=c17 -O0 -g3 -Wall -Wextra -Wpedantic -Werror' all

test: $(BUILD)/p100sh $(BUILD)/test_shell $(BUILD)/test_helper $(BUILD)/test_execute
	$(BUILD)/test_shell
	$(BUILD)/test_execute $(abspath $(BUILD)/test_helper)
	SHELL_BIN=$(abspath $(BUILD)/p100sh) HELPER_BIN=$(abspath $(BUILD)/test_helper) $(PYTHON) -m unittest discover -s tests -p 'test_integration.py' -v

asan:
	$(MAKE) BUILD=build/asan CFLAGS='-std=c17 -O1 -g -Wall -Wextra -Wpedantic -Werror -fno-omit-frame-pointer -fsanitize=address' LDFLAGS=-fsanitize=address test

ubsan:
	$(MAKE) BUILD=build/ubsan CFLAGS='-std=c17 -O1 -g -Wall -Wextra -Wpedantic -Werror -fno-omit-frame-pointer -fsanitize=undefined -fno-sanitize-recover=all' LDFLAGS=-fsanitize=undefined test

coverage:
	$(PYTHON) scripts/coverage.py

demo: all $(BUILD)/test_helper
	SHELL_BIN=$(abspath $(BUILD)/p100sh) HELPER_BIN=$(abspath $(BUILD)/test_helper) $(PYTHON) tests/demo.py

clean:
	rm -rf build
