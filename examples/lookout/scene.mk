lookout_dir := $(OUT)/lookout
lookout_lib := $(lookout_dir)/lookout
lookout_src := examples/lookout blood/atelier
$(lookout_lib).a $(lookout_lib).h &: $(foreach pkg,$(lookout_src),$(wildcard $(pkg)/*.blood) $(pkg)) tools/blood.sh
	bash tools/blood.sh examples/lookout $(lookout_dir) lookout standalone blood/atelier

.PHONY: lookout-build lookout-test
lookout-build: $(lookout_lib).a $(lookout_lib).h
lookout-test:
	bash tools/blood.sh examples/lookout $(lookout_dir) lookout test blood/atelier

.PHONY: lookout
$(lookout_dir)/check: tests/lookout.cpp include/alpine/blood.hpp $(lookout_lib).a $(lookout_lib).h
	$(compile) -I$(lookout_dir) $< $(lookout_lib).a -o $@
lookout: $(lookout_dir)/check
	$(lookout_dir)/check
