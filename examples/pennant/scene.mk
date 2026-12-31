pennant_dir := $(OUT)/pennant
pennant_lib := $(pennant_dir)/pennant
pennant_src := examples/pennant blood/atelier
$(pennant_lib).a $(pennant_lib).h &: $(foreach pkg,$(pennant_src),$(wildcard $(pkg)/*.blood) $(pkg)) tools/blood.sh
	bash tools/blood.sh examples/pennant $(pennant_dir) pennant standalone blood/atelier

.PHONY: pennant-build pennant-test
pennant-build: $(pennant_lib).a $(pennant_lib).h
pennant-test:
	bash tools/blood.sh examples/pennant $(pennant_dir) pennant test blood/atelier

.PHONY: pennant pennant-metal
$(pennant_dir)/check: tests/pennant.cpp tests/pennant_reference.hpp tests/metal_mask.hpp platform/metal/probe.hpp $(pennant_lib).a $(pennant_lib).h
	$(compile) -I$(pennant_dir) $< $(pennant_lib).a -o $@
pennant: $(pennant_dir)/check
	$(pennant_dir)/check
pennant-metal: pennant-build
	bash tools/metal-check.sh $(pennant_dir) $(pennant_dir)
