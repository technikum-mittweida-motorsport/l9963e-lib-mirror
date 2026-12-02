# l9963e-lib - build and test entry point
#
#   make            build the library with strict flags and run all unit tests (host)
#   make lib        build build/libl9963e.a only
#   make test       run all Unity unit tests
#   make py         run the Python reference-model tests (pytest + Hypothesis)
#   make gen        regenerate register header/docs and golden vectors
#   make gen-check  fail if generated files are stale (CI)
#   make cross      compile the core with the PowerPC VLE GCC 4.9.4 (big endian) - set PPC_GCC
#   make coverage   unit tests with gcov line coverage report
#   make misra      cppcheck with the MISRA C:2012 addon
#   make ci         everything a CI pipeline runs on every push
#   make clean
#
# Works with GNU make on Linux and with mingw32-make from a POSIX shell (Git Bash) on Windows.

ifeq ($(origin CC),default)
  CC := gcc
endif
ifeq ($(origin CXX),default)
  CXX := g++
endif
BUILD   ?= build
SANITIZE ?= auto

ifeq ($(OS),Windows_NT)
  EXE := .exe
  PYTHON ?= $(if $(wildcard .venv/Scripts/python.exe),.venv/Scripts/python.exe,python)
  ifeq ($(SANITIZE),auto)
    SANITIZE := 0
  endif
else
  EXE :=
  PYTHON ?= $(if $(wildcard .venv/bin/python),.venv/bin/python,python3)
  ifeq ($(SANITIZE),auto)
    SANITIZE := 1
  endif
endif

INC      := -Iinclude
SRC      := $(wildcard src/*.c)
OBJ      := $(patsubst src/%.c,$(BUILD)/obj/%.o,$(SRC))

# Strict flags for the library itself (C99, no extensions, warnings are errors)
WARN     := -Wall -Wextra -Werror -pedantic -Wconversion -Wsign-conversion -Wshadow -Wstrict-prototypes \
            -Wmissing-prototypes -Wcast-qual -Wundef -Wdouble-promotion -Wswitch-default
CSTD     := -std=c99
OPT      ?= -O2 -g
SAN_ON    := -fsanitize=address -fsanitize=undefined -fno-sanitize-recover=all -fno-omit-frame-pointer
SAN_FLAGS := $(if $(filter 1,$(SANITIZE)),$(SAN_ON))
COV_FLAGS :=
CFLAGS_LIB := $(CSTD) $(WARN) $(OPT) $(INC) $(SAN_FLAGS) $(COV_FLAGS) $(EXTRA_CFLAGS)

# Tests: same language level, slightly relaxed (Unity macros trigger -Wconversion)
UNITY_DIR  := test/vendor/unity
CFLAGS_TEST := $(CSTD) -Wall -Wextra -Werror $(OPT) $(INC) -I$(UNITY_DIR) -Itest/unit -DUNITY_INCLUDE_DOUBLE \
               $(SAN_FLAGS) $(COV_FLAGS) $(EXTRA_CFLAGS)
TESTS      := $(patsubst test/unit/%.c,%,$(wildcard test/unit/test_*.c))
SIM_TESTS  := $(patsubst test/sim/%.c,%,$(wildcard test/sim/test_*.c))
TEST_BINS  := $(patsubst %,$(BUILD)/test/%$(EXE),$(TESTS)) $(patsubst %,$(BUILD)/test/sim_%$(EXE),$(SIM_TESTS))
SIM_SRC    := $(wildcard sim/*.c) $(wildcard trace/*.c)

.PHONY: all lib shared test hil-sim example examples-linux py gen gen-check cross coverage misra fuzz fuzz-libfuzzer ci clean

all: lib test

lib: $(BUILD)/libl9963e.a

$(BUILD)/obj/%.o: src/%.c $(wildcard include/l9963e/*.h)
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS_LIB) -c $< -o $@

$(BUILD)/libl9963e.a: $(OBJ)
	@mkdir -p $(dir $@)
	$(AR) rcs $@ $^

$(BUILD)/unity.o: $(UNITY_DIR)/unity.c
	@mkdir -p $(dir $@)
	$(CC) $(CSTD) $(OPT) -I$(UNITY_DIR) -DUNITY_INCLUDE_DOUBLE $(SAN_FLAGS) -c $< -o $@

$(BUILD)/test/%$(EXE): test/unit/%.c $(BUILD)/libl9963e.a $(BUILD)/unity.o $(wildcard test/unit/*.h)
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS_TEST) $< $(BUILD)/unity.o $(BUILD)/libl9963e.a -o $@

# simulator tests build the sources themselves, with every optional feature enabled
SIM_DEFS := -DL9963E_ENABLE_NVM_WRITE=1
$(BUILD)/test/sim_%$(EXE): test/sim/%.c $(SIM_SRC) $(SRC) $(BUILD)/unity.o $(wildcard test/sim/*.h sim/*.h trace/*.h include/l9963e/*.h src/*.h)
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS_TEST) $(SIM_DEFS) -Isim -Itrace -Itest/sim -Isrc $< $(SIM_SRC) $(SRC) $(BUILD)/unity.o -o $@

# C++ wrapper tests (cpp/l9963e.hpp): library + simulator as a C archive, test as C++11
# without exceptions/RTTI like on an embedded target
CXXFLAGS_TEST := -std=c++11 -fno-exceptions -fno-rtti -Wall -Wextra -Werror -pedantic $(OPT) $(INC) -Icpp -Isim \
                 -I$(UNITY_DIR) -DUNITY_INCLUDE_DOUBLE $(SAN_FLAGS) $(COV_FLAGS) $(EXTRA_CFLAGS)
SIMLIB_OBJ := $(patsubst %.c,$(BUILD)/simobj/%.o,$(notdir $(SRC) $(SIM_SRC)))
CPP_TESTS  := $(patsubst test/cpp/%.cpp,%,$(wildcard test/cpp/test_*.cpp))
CPP_BINS   := $(patsubst %,$(BUILD)/test/cpp_%$(EXE),$(CPP_TESTS))
TEST_BINS  += $(CPP_BINS)

$(BUILD)/simobj/%.o: src/%.c $(wildcard include/l9963e/*.h src/*.h)
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS_TEST) $(SIM_DEFS) -Isim -Isrc -c $< -o $@

$(BUILD)/simobj/%.o: sim/%.c $(wildcard include/l9963e/*.h sim/*.h)
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS_TEST) $(SIM_DEFS) -Isim -Isrc -c $< -o $@

$(BUILD)/simobj/%.o: trace/%.c $(wildcard include/l9963e/*.h trace/*.h)
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS_TEST) -Itrace -c $< -o $@

$(BUILD)/libl9963e_sim.a: $(SIMLIB_OBJ)
	$(AR) rcs $@ $^

$(BUILD)/test/cpp_%$(EXE): test/cpp/%.cpp cpp/l9963e.hpp $(BUILD)/libl9963e_sim.a $(BUILD)/unity.o
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS_TEST) $< $(BUILD)/unity.o $(BUILD)/libl9963e_sim.a -o $@

# hardware-in-the-loop tests (test/hil), built for the host against the simulator so the
# test code itself is checked on every push; target builds: test/hil/README.md
HIL_BIN   := $(BUILD)/test/hil_sim$(EXE)
TEST_BINS += $(HIL_BIN)
$(HIL_BIN): $(wildcard test/hil/*.c test/hil/*.h) $(BUILD)/libl9963e_sim.a $(BUILD)/unity.o
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS_TEST) -DHIL_SIMULATOR=1 -Isim -Itest/hil test/hil/test_hil.c test/hil/hil_common.c test/hil/hil_sim.c 	    $(BUILD)/unity.o $(BUILD)/libl9963e_sim.a -o $@

# the same tests with an application configuration (hil_app_config, -DHIL_APP_CONFIG=1)
HIL_APP_BIN := $(BUILD)/test/hil_sim_appcfg$(EXE)
TEST_BINS += $(HIL_APP_BIN)
$(HIL_APP_BIN): $(wildcard test/hil/*.c test/hil/*.h) $(BUILD)/libl9963e_sim.a $(BUILD)/unity.o
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS_TEST) -DHIL_APP_CONFIG=1 -DHIL_SIMULATOR=1 -Isim -Itest/hil test/hil/test_hil.c test/hil/hil_common.c test/hil/hil_sim.c \
	    $(BUILD)/unity.o $(BUILD)/libl9963e_sim.a -o $@

hil-sim: $(HIL_BIN) $(HIL_APP_BIN)
	./$(HIL_BIN)
	./$(HIL_APP_BIN)

# host example against the simulator (docs/getting-started.md)
$(BUILD)/example/host-sim$(EXE): examples/host-sim/main.c $(BUILD)/libl9963e_sim.a
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS_TEST) -Isim $< $(BUILD)/libl9963e_sim.a -o $@

example: $(BUILD)/example/host-sim$(EXE)
	./$(BUILD)/example/host-sim$(EXE)

# Linux spidev example (compile only; needs linux/spi/spidev.h)
examples-linux: $(BUILD)/libl9963e.a
	@mkdir -p $(BUILD)/example
	$(CC) $(CFLAGS_TEST) examples/linux-spidev/l9963e_port_spidev.c $(BUILD)/libl9963e.a -o $(BUILD)/example/spidev

test: $(TEST_BINS)
	@fail=0; for t in $(TEST_BINS); do echo "== $$t"; ./$$t || fail=1; done; \
	 if [ $$fail -ne 0 ]; then echo "UNIT TESTS FAILED"; exit 1; else echo "ALL UNIT TESTS PASSED"; fi

ifeq ($(OS),Windows_NT)
  SHARED := $(BUILD)/l9963e.dll
else
  SHARED := $(BUILD)/libl9963e.so
endif

shared: $(SHARED)

$(SHARED): $(SRC) $(wildcard include/l9963e/*.h)
	@mkdir -p $(dir $@)
	$(CC) $(CSTD) $(WARN) -O2 -fPIC -shared $(INC) $(SRC) -o $@

py: $(SHARED)
	$(PYTHON) -m pytest -q test/py

gen:
	$(PYTHON) tools/regsgen/gen.py
	$(PYTHON) test/py/gen_golden.py

gen-check:
	$(PYTHON) tools/regsgen/gen.py --check
	$(PYTHON) test/py/gen_golden.py --check

# ---- big-endian cross compile check (PowerPC e200z4 VLE, the AMS target compiler) ----
PPC_GCC ?= ppc-freevle-eabi-gcc
PPC_GXX ?= $(patsubst %gcc,%g++,$(patsubst %gcc.exe,%g++.exe,$(PPC_GCC)))
PPC_FLAGS := -mcpu=e200z4 -mvle -meabi -msdata=none -std=c99 -Wall -Wextra -Werror -pedantic -Wconversion -O2 $(INC)
PPC_CXXFLAGS := -mcpu=e200z4 -mvle -meabi -msdata=none -std=gnu++11 -fno-exceptions -fno-rtti -Wall -Wextra -Werror -O2 \
                $(INC) -Icpp
cross:
	@mkdir -p $(BUILD)/ppc
	@for s in $(SRC); do echo "PPC $$s"; "$(PPC_GCC)" $(PPC_FLAGS) -c $$s -o $(BUILD)/ppc/$$(basename $$s .c).o || exit 1; done
	@echo "PPC trace/l9963e_trace_rec.c"; "$(PPC_GCC)" $(PPC_FLAGS) -Itrace -c trace/l9963e_trace_rec.c -o $(BUILD)/ppc/l9963e_trace_rec.o
	@echo "PPC cpp/l9963e.hpp"; "$(PPC_GXX)" $(PPC_CXXFLAGS) -x c++ -fsyntax-only cpp/l9963e.hpp
	@echo "CROSS BUILD OK"

coverage:
	$(MAKE) clean
	$(MAKE) test COV_FLAGS=--coverage OPT="-O0 -g" BUILD=$(BUILD)
	@mkdir -p $(BUILD)/cov
	@if command -v gcovr >/dev/null 2>&1; then gcovr -r . --filter src/ --txt; \
	 else $(PYTHON) -m gcovr -r . --filter src/ --txt 2>/dev/null || (cd $(BUILD)/obj && gcov -n *.gcda | grep -A1 "File '.*src"); fi

# ---- fuzzing ----
FUZZ_RUNS ?= 200000
FUZZERS := $(patsubst test/fuzz/%.c,%,$(wildcard test/fuzz/fuzz_*.c))
fuzz:
	@mkdir -p $(BUILD)/fuzz
	@for f in $(FUZZERS); do \
	  $(CC) $(CSTD) -O1 -g $(INC) $(SAN_FLAGS) -DL9963E_FUZZ_STANDALONE test/fuzz/$$f.c $(SRC) -o $(BUILD)/fuzz/$$f$(EXE) || exit 1; \
	  ./$(BUILD)/fuzz/$$f$(EXE) -runs=$(FUZZ_RUNS) $$(ls test/fuzz/corpus/$$f/* 2>/dev/null) || exit 1; done

# libFuzzer variant (clang, Linux CI): make fuzz-libfuzzer FUZZ_TIME=600
FUZZ_TIME ?= 60
fuzz-libfuzzer:
	@mkdir -p $(BUILD)/libfuzzer
	@for f in $(FUZZERS); do \
	  clang -std=c99 -g -O1 $(INC) -fsanitize=fuzzer,address,undefined test/fuzz/$$f.c $(SRC) -o $(BUILD)/libfuzzer/$$f || exit 1; \
	  mkdir -p test/fuzz/corpus/$$f; \
	  ./$(BUILD)/libfuzzer/$$f -max_total_time=$(FUZZ_TIME) test/fuzz/corpus/$$f || exit 1; done

# MISRA C:2012 via the cppcheck addon. Rule texts are licensed by MISRA and not shipped; the
# check reports rule numbers. Accepted deviations: tools/misra/deviations.md + suppressions.txt.
CPPCHECK ?= cppcheck
misra:
	$(CPPCHECK) --std=c99 --enable=warning,style,performance,portability --addon=misra --inline-suppr \
	  -UL9963E_USER_CFG_FILE --suppressions-list=tools/misra/suppressions.txt --error-exitcode=1 -Iinclude src

ci: gen-check all example py misra

clean:
	rm -rf $(BUILD)
