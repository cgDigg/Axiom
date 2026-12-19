# Independent GNU Make build. Run from src, or use make -C src.
.DEFAULT_GOAL := all
SHELL := /bin/bash
MODE ?= Release
HOST_SYSTEM := $(shell uname -s)
HOST_PLATFORM := $(if $(filter Darwin,$(HOST_SYSTEM)),macos,$(if $(filter Linux,$(HOST_SYSTEM)),linux,unsupported))
ifeq ($(HOST_PLATFORM),unsupported)
$(error GNU Make build requires Linux or macOS; use NMake on Windows)
endif
BUILD ?= build-make/$(HOST_PLATFORM)/$(MODE)
PREFIX ?= $(CURDIR)/dist
RUNTIME_REWRITE ?= 0
RUNTIME_OBJECT ?=
include ../tools/make/targets.mk
ifneq ($(words $(MODE)),1)
$(error MODE must be Debug or Release)
endif
ifneq ($(filter $(MODE),Debug Release),$(MODE))
$(error MODE must be Debug or Release)
endif
ifneq ($(words $(CURDIR)),1)
$(error GNU Make source directory must not contain whitespace)
endif
ifneq ($(words $(BUILD)),1)
$(error Build cache path must not contain whitespace)
endif
ifeq ($(shell uname -s),Darwin)
SHARED_EXT := dylib
SHARED_FLAGS := -dynamiclib
SHARED_ID_FLAGS = -Wl,-install_name,@rpath/$(@F)
DL_LIBS :=
RPATH := -Wl,-rpath,@loader_path
else
SHARED_EXT := so
SHARED_FLAGS := -shared
SHARED_ID_FLAGS = -Wl,-soname,$(@F)
DL_LIBS := -ldl
RPATH := -Wl,-rpath,'$$ORIGIN'
endif
BIN := $(BUILD)/bin
LIB := $(BUILD)/lib
STD := $(BIN)/libAxiomStd.$(SHARED_EXT)
CORE_DLL := $(BIN)/libAxiomCore.$(SHARED_EXT)
CORE_LIB := $(LIB)/libaxiom_bytecode.a
JIT_LIB := $(LIB)/libaxiom_asmjit.a
ASMJIT_SOURCES := $(shell find libs/asmjit -name '*.cpp' ! -name '*_test.cpp' ! -name '*_bench.cpp' | LC_ALL=C sort)
CPPFLAGS += -Iinclude -I$(BUILD) -IClib/include -isystem libs -DASMJIT_STATIC -DAXIOM_AOT_ASSEMBLY_GAS=1
CPPFLAGS += -DAXIOM_TEST_SOURCE_DIR='"$(CURDIR)"' -DAXIOM_OS_COMMAND_PROBE='"$(abspath $(BIN))/process_probe"'
CPPFLAGS += -DAXIOM_TEST_ASSEMBLER='"$(abspath $(BIN))/tools/axiom-as"' -DAXIOM_TEST_LINKER='"$(abspath $(BIN))/tools/axiom-ld"'
CXXFLAGS += -std=c++20 -fPIC -pthread -Wall -Wextra -Wpedantic -Werror
CFLAGS += -std=c11 -fPIC -Wall -Wextra -Wpedantic -Werror
export CXX CC
ifeq ($(MODE),Release)
CXXFLAGS += -O3 -DNDEBUG
CFLAGS += -O3 -DNDEBUG
else
CXXFLAGS += -O0 -g
CFLAGS += -O0 -g
endif
ifeq ($(RUNTIME_REWRITE),1)
ifeq ($(RUNTIME_OBJECT),)
$(error RUNTIME_REWRITE=1 requires RUNTIME_OBJECT)
endif
CPPFLAGS += -DAXIOM_RUNTIME_REWRITE=1
endif
WITH_LTO ?= 0
ifneq ($(filter $(WITH_LTO),0 1),$(WITH_LTO))
$(error WITH_LTO must be 0 or 1)
endif
ifeq ($(WITH_LTO),1)
CXXFLAGS += -flto
CFLAGS += -flto
LDFLAGS += -flto
endif
ifneq ($(filter $(abspath build-make/$(HOST_PLATFORM))/%,$(abspath $(BUILD))),$(abspath $(BUILD)))
$(error Build cache must be a child of src/build-make/$(HOST_PLATFORM))
endif
# The direct Make entry uses the same on-disk format marker as the wrappers.
# Dry-run, query and clean must not invalidate an existing directory.
ifeq ($(strip $(foreach flag,n q t,$(findstring $(flag),$(filter-out --%,$(firstword $(MAKEFLAGS)))))),)
ifneq ($(MAKECMDGOALS),clean)
CACHE_READY := $(shell bash ../tools/build-cache.sh "$(CURDIR)" "$(abspath $(BUILD))" && printf ok)
ifneq ($(CACHE_READY),ok)
$(error Cannot prepare versioned build cache)
endif
endif
endif
LTO_CONFIG := $(BUILD)/lto-config.txt
$(shell mkdir -p "$(BUILD)"; printf '%s\n' '$(WITH_LTO)' | cmp -s - "$(LTO_CONFIG)" || printf '%s\n' '$(WITH_LTO)' > "$(LTO_CONFIG)")
LDLIBS += -pthread $(DL_LIBS)
CORE_OBJECTS := $(patsubst %.cpp,$(BUILD)/obj/%.o,$(CORE_SOURCES))
JIT_OBJECTS := $(patsubst %.cpp,$(BUILD)/obj/%.o,$(ASMJIT_SOURCES))
STDLIB_OBJECTS := $(patsubst %.cpp,$(BUILD)/obj/%.o,$(STDLIB_SOURCES)) $(patsubst %.c,$(BUILD)/obj/%.o,$(STDLIB_C_SOURCES))
ALL_TARGETS := $(TOOLS)
ifneq ($(NOTEST),1)
ALL_TARGETS += $(TESTS) $(CORE_TESTS) $(STD_TESTS) $(EXTRA_TARGETS)
endif
$(foreach target,$(ALL_TARGETS),$(eval $(target)_SOURCE ?= src/cpp/tests/$(target).cpp))
object_for = $(BUILD)/obj/$(patsubst %.cpp,%.o,$(1))
$(foreach target,$(TESTS) $(CORE_TESTS) $(STD_TESTS) $(EXTRA_TARGETS),$(eval $(call object_for,$($(target)_SOURCE)): CXXFLAGS := $(filter-out -DNDEBUG,$(CXXFLAGS))))
$(CORE_OBJECTS) $(JIT_OBJECTS) $(STDLIB_OBJECTS) $(foreach target,$(ALL_TARGETS),$(call object_for,$($(target)_SOURCE))): Makefile ../tools/make/targets.mk $(LTO_CONFIG)
ALL_BINARIES := $(addprefix $(BIN)/,$(ALL_TARGETS)) $(addprefix $(BIN)/tools/,$(FAKE_TOOLS)) $(if $(filter 1,$(NOTEST)),,$(BIN)/run_list_c_test)

.PHONY: all native stdlib test install clean runtime-object
all: stdlib
native: $(ALL_BINARIES) $(CORE_DLL) $(BIN)/libsample.$(SHARED_EXT) $(BIN)/include/AxiomStd.hpp
ifneq ($(NOTEST),1)
native: $(BIN)/libdynamic_import_probe.$(SHARED_EXT)
endif
stdlib: native
	@bash ../tools/compile-stdlib.sh --compiler "$(abspath $(BIN))/axiomc" --library-directory "$(abspath $(BIN))" --output "$(abspath $(BIN))/std"
test: stdlib
	@bash ../tools/make/test.sh "$(abspath $(BUILD))"
install: $(if $(filter 1,$(NOTEST)),stdlib,test)
	@bash ../tools/make/install.sh "$(abspath $(BUILD))" "$(PREFIX)"
clean:
	@bash ../tools/make/clean.sh "$(abspath $(BUILD))"

$(BUILD)/obj/src/cpp/aot/aot.o: CPPFLAGS += -DAXIOM_NATIVE_STDLIB_PATH='"$(abspath $(STD))"' -DAXIOM_NATIVE_STDLIB_LINK='"$(abspath $(STD))"'
$(BUILD)/obj/src/cpp/runtime/runtime.o: CPPFLAGS += -DAXIOM_CORE_BUILD
$(STDLIB_OBJECTS): CPPFLAGS += -DAXIOM_STDLIB_BUILD
$(BUILD)/obj/%.o: %.c $(LTO_CONFIG)
	@mkdir -p "$(@D)"
	$(CC) $(CPPFLAGS) $(CFLAGS) -MMD -MP -c "$<" -o "$@"
$(BUILD)/obj/%.o: %.cpp $(LTO_CONFIG)
	@mkdir -p "$(@D)"
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -MMD -MP -c "$<" -o "$@"
$(BUILD)/obj/libs/asmjit/%.o: libs/asmjit/%.cpp
	@mkdir -p "$(@D)"
	$(CXX) -isystem libs -DASMJIT_STATIC $(filter-out -Wall -Wextra -Wpedantic -Werror,$(CXXFLAGS)) -MMD -MP -c "$<" -o "$@"
$(STD): $(STDLIB_OBJECTS)
	@mkdir -p "$(@D)/include"
	$(CXX) $(SHARED_FLAGS) $(SHARED_ID_FLAGS) $(LDFLAGS) $^ $(LDLIBS) -lm -o "$@"
	cp Clib/include/AxiomStd.hpp Clib/include/object.hpp "$(@D)/include/"
$(BIN)/include/AxiomStd.hpp: Clib/include/AxiomStd.hpp Clib/include/object.hpp
	@mkdir -p "$(@D)"
	cp Clib/include/AxiomStd.hpp Clib/include/object.hpp "$(@D)/"
$(JIT_LIB): $(JIT_OBJECTS)
	@mkdir -p "$(@D)"
	$(AR) rcs "$@" $^
$(CORE_OBJECTS): | $(STD)
$(CORE_LIB): $(CORE_OBJECTS) $(if $(filter 1,$(RUNTIME_REWRITE)),$(RUNTIME_OBJECT))
	@mkdir -p "$(@D)"
	$(AR) rcs "$@" $^
$(CORE_DLL): $(BUILD)/obj/src/cpp/runtime/runtime.o $(CORE_LIB) $(JIT_LIB) $(STD)
	$(CXX) $(SHARED_FLAGS) $(SHARED_ID_FLAGS) $(RPATH) $(LDFLAGS) $^ $(LDLIBS) -o "$@"
$(BIN)/libsample.$(SHARED_EXT): $(BUILD)/obj/Clib/sample.o
	$(CXX) $(SHARED_FLAGS) $(SHARED_ID_FLAGS) $(LDFLAGS) $^ -o "$@"
$(BIN)/libdynamic_import_probe.$(SHARED_EXT): $(BUILD)/obj/src/cpp/tests/dynamic_import_probe.o
	$(CXX) $(SHARED_FLAGS) $(SHARED_ID_FLAGS) $(LDFLAGS) $^ -o "$@"
define executable
$(BIN)/$(1): $(call object_for,$($(1)_SOURCE)) $(CORE_LIB) $(JIT_LIB) $(STD) $(CORE_DLL)
	$$(CXX) $$(RPATH) $$(LDFLAGS) $$^ $$(LDLIBS) -o "$$@"
endef
$(foreach target,$(ALL_TARGETS),$(eval $(call executable,$(target))))
define fake_executable
$(BIN)/tools/$(1): $(BUILD)/obj/$(patsubst %.cpp,%.o,$($(1)_SOURCE))
	@mkdir -p "$$(@D)"
	$$(CXX) $$(LDFLAGS) $$^ -o "$$@"
endef
$(foreach target,$(FAKE_TOOLS),$(eval $(call fake_executable,$(target))))
$(BUILD)/dump_program.h: $(BIN)/axiomc $(BIN)/axbin-dump tool/tests/dump_program.ax
	"$(BIN)/axiomc" tool/tests/dump_program.ax -o "$(BUILD)/dump_program.axbin"
	"$(BIN)/axbin-dump" --list "$(BUILD)/dump_program.axbin" -o "$@"
$(BUILD)/obj/src/cpp/tests/run_list_c_test.o: src/cpp/tests/run_list_c_test.c $(BUILD)/dump_program.h
	@mkdir -p "$(@D)"
	$(CC) -Iinclude -I$(BUILD) -Wall -Wextra -Werror -MMD -MP -c "$<" -o "$@"
$(BIN)/run_list_c_test: $(BUILD)/obj/src/cpp/tests/run_list_c_test.o $(CORE_DLL)
	$(CXX) $(RPATH) $(LDFLAGS) $^ -o "$@"
runtime-object: $(BIN)/axiomc $(BIN)/axiom-aot
	@mkdir -p "$(BUILD)/runtime"
	"$(BIN)/axiomc" src/axiom/crc32.ax src/axiom/numeric.ax src/axiom/text.ax src/axiom/classify.ax --library -o "$(BUILD)/runtime/primitives.axbin"
	"$(BIN)/axiom-aot" "$(BUILD)/runtime/primitives.axbin" --library --object --system-tools --assembler "$(AS)" -o "$(BUILD)/runtime/primitives.o"
-include $(shell test ! -d "$(BUILD)/obj" || find "$(BUILD)/obj" -name '*.d')
