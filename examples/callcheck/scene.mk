callcheck_dir := $(OUT)/callcheck
callcheck := $(callcheck_dir)/callcheck

$(callcheck): examples/callcheck $(wildcard examples/callcheck/*.blood) tools/blood.sh
	bash tools/blood.sh examples/callcheck $(callcheck_dir) callcheck exe

.PHONY: callcheck-build callcheck-test
callcheck-build: $(callcheck)
callcheck-test:
	bash tools/blood.sh examples/callcheck $(callcheck_dir) callcheck test

LLVM_CONFIG ?= llvm-config-18
CLANGXX ?= clang++
callcheck_exports := $(callcheck_dir)/exports
callcheck_outputs := $(addprefix $(callcheck_exports)/,parcel_rt.a parcel_rt.h alpine_parcel_rotate.ll alpine_parcel_shift.ll)
$(callcheck_outputs) &: examples/parcel $(wildcard examples/parcel/*.blood) tools/blood.sh examples/callcheck/capture.sh
	bash examples/callcheck/capture.sh examples/parcel $(callcheck_exports) parcel_rt alpine_parcel_rotate alpine_parcel_shift

$(callcheck_dir)/llvm-layout: examples/callcheck/llvm.cpp
	mkdir -p $(callcheck_dir)
	$(CXX) -O1 $$($(LLVM_CONFIG) --cxxflags) $< $$($(LLVM_CONFIG) --ldflags --libs core irreader --system-libs) -o $@

.PHONY: callcheck-exports callcheck
callcheck-exports: $(callcheck_outputs)
callcheck: $(callcheck) $(callcheck_dir)/llvm-layout callcheck-exports
	bash examples/callcheck/proof.sh "$(callcheck_dir)" "$(CLANGXX)"

.PHONY: callcheck-capture-test
callcheck-capture-test:
	bash tests/callcheck-capture.sh
callcheck-test: callcheck-capture-test
