# GeoSearch C engine - standalone build (no Python/Node required).
CC       ?= gcc
CSTD     := -std=c11
WARN     := -Wall -Wextra -Wpedantic -Wshadow -Wconversion -Wno-sign-conversion -Wno-missing-field-initializers -Werror
OPT      ?= -O2
INC      := -Iinclude
SRC      := $(wildcard src/*.c)
TESTS    := heap select hash kdtree_build search dynamic geo features graph
BUILD    := build

CFLAGS   := $(CSTD) $(WARN) $(OPT) $(INC) -g
ASAN     := -fsanitize=address,undefined -fno-omit-frame-pointer -O1

all: lib tests

lib: $(BUILD)/libgeosearch.so
$(BUILD)/libgeosearch.so: $(SRC) $(wildcard include/*.h)
	@mkdir -p $(BUILD)
	$(CC) $(CFLAGS) -fPIC -shared -o $@ $(SRC) -lm

tests: $(TESTS:%=$(BUILD)/test_%)
$(BUILD)/test_%: tests/test_%.c $(SRC) $(wildcard include/*.h) tests/test_util.h
	@mkdir -p $(BUILD)
	$(CC) $(CFLAGS) -o $@ $< $(SRC) -lm

test: tests
	@set -e; for t in $(TESTS); do ./$(BUILD)/test_$$t; done

# AddressSanitizer + UBSan build and run
asan:
	@mkdir -p $(BUILD)/asan
	@set -e; for t in $(TESTS); do \
	  $(CC) $(CSTD) $(WARN) $(ASAN) -g $(INC) -o $(BUILD)/asan/test_$$t tests/test_$$t.c $(SRC) -lm; \
	  ./$(BUILD)/asan/test_$$t; done

valgrind: tests
	@set -e; for t in $(TESTS); do \
	  valgrind --leak-check=full --error-exitcode=1 -q ./$(BUILD)/test_$$t quick; done

clean:
	rm -rf $(BUILD)
.PHONY: all lib tests test asan valgrind clean

# Trace/stat overhead measurement (informational; run on an otherwise idle machine)
overhead:
	@mkdir -p $(BUILD)
	$(CC) $(CFLAGS) -o $(BUILD)/trace_overhead bench/trace_overhead.c $(SRC) -lm
	$(CC) $(CFLAGS) -DGS_NO_TRACE -o $(BUILD)/trace_overhead_notrace bench/trace_overhead.c $(SRC) -lm
	./$(BUILD)/trace_overhead
	./$(BUILD)/trace_overhead_notrace
.PHONY: overhead

# Benchmarks: make bench OUT=../data/bench_results   (quick smoke test: make bench-quick)
OUT ?= ../data/bench_results
BENCH_FLAGS := $(CSTD) $(WARN) -O2 $(INC)
bench: $(SRC) bench/bench.c
	@mkdir -p $(BUILD) $(OUT)
	$(CC) $(BENCH_FLAGS) '-DGS_BUILD_FLAGS="$(BENCH_FLAGS)"' -o $(BUILD)/bench bench/bench.c $(SRC) -lm
	./$(BUILD)/bench $(OUT)
bench-quick: $(SRC) bench/bench.c
	@mkdir -p $(BUILD) /tmp/gs_bench_quick
	$(CC) $(BENCH_FLAGS) '-DGS_BUILD_FLAGS="$(BENCH_FLAGS)"' -o $(BUILD)/bench bench/bench.c $(SRC) -lm
	./$(BUILD)/bench /tmp/gs_bench_quick quick
.PHONY: bench bench-quick
