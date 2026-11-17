# signal-forecaster build
#
#   make            sanitized build of ./signal-forecaster (ASan + UBSan, warnings are errors)
#   make test       build and run the unit tests under ASan/UBSan with leak detection
#   make check      test + a sample forecast + a scripted REPL session, all sanitized
#   make release    optimised, unsanitized ./signal-forecaster-release
#   make data       regenerate the synthetic CSVs in data/ (deterministic)
#   make clean

CXX      ?= g++
CXXFLAGS := -std=c++20 -Wall -Wextra -Werror -pedantic
SANFLAGS := -fsanitize=address,undefined -fno-sanitize-recover=undefined \
            -fno-omit-frame-pointer -g -O1
RELFLAGS := -O2 -DNDEBUG
CPPFLAGS := -Iinclude -MMD -MP

BUILD    := build
SRCS     := $(wildcard src/*.cpp)
LIB_SRCS := $(filter-out src/main.cpp,$(SRCS))

DBG_OBJS     := $(SRCS:src/%.cpp=$(BUILD)/debug/%.o)
DBG_LIB_OBJS := $(LIB_SRCS:src/%.cpp=$(BUILD)/debug/%.o)
REL_OBJS     := $(SRCS:src/%.cpp=$(BUILD)/release/%.o)
TEST_OBJ     := $(BUILD)/debug/test_all.o

BIN      := signal-forecaster
REL_BIN  := signal-forecaster-release
TEST_BIN := $(BUILD)/test_all
GEN_BIN  := $(BUILD)/generate_data

# Fail loudly on any leak or undefined behaviour.
SAN_ENV := ASAN_OPTIONS=detect_leaks=1:abort_on_error=0 \
           UBSAN_OPTIONS=print_stacktrace=1:halt_on_error=1

.PHONY: all test check release data clean
.DEFAULT_GOAL := all

all: $(BIN)

$(BIN): $(DBG_OBJS)
	$(CXX) $(CXXFLAGS) $(SANFLAGS) $^ -o $@

$(REL_BIN): $(REL_OBJS)
	$(CXX) $(CXXFLAGS) $(RELFLAGS) $^ -o $@

release: $(REL_BIN)

$(TEST_BIN): $(TEST_OBJ) $(DBG_LIB_OBJS)
	$(CXX) $(CXXFLAGS) $(SANFLAGS) $^ -o $@

$(GEN_BIN): tools/generate_data.cpp | $(BUILD)
	$(CXX) $(CXXFLAGS) $(SANFLAGS) $< -o $@

$(BUILD)/debug/%.o: src/%.cpp | $(BUILD)/debug
	$(CXX) $(CXXFLAGS) $(SANFLAGS) $(CPPFLAGS) -c $< -o $@

$(BUILD)/debug/test_all.o: tests/test_all.cpp | $(BUILD)/debug
	$(CXX) $(CXXFLAGS) $(SANFLAGS) $(CPPFLAGS) -c $< -o $@

$(BUILD)/release/%.o: src/%.cpp | $(BUILD)/release
	$(CXX) $(CXXFLAGS) $(RELFLAGS) $(CPPFLAGS) -c $< -o $@

$(BUILD) $(BUILD)/debug $(BUILD)/release:
	mkdir -p $@

test: $(TEST_BIN)
	$(SAN_ENV) ./$(TEST_BIN)

check: test $(BIN)
	$(SAN_ENV) ./$(BIN) --ticker NVDA --horizon 5 --top-k 5
	printf 'scan all\nregime\npeers AMD\nset horizon 3\nundo\nquit\n' | $(SAN_ENV) ./$(BIN) --interactive

data: $(GEN_BIN)
	$(SAN_ENV) ./$(GEN_BIN) data

clean:
	rm -rf $(BUILD) $(BIN) $(REL_BIN)

-include $(DBG_OBJS:.o=.d) $(REL_OBJS:.o=.d) $(TEST_OBJ:.o=.d)
