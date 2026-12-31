runner_dir := $(OUT)/runner
runner_lib := $(runner_dir)/runner
runner_src := examples/runner blood/atelier
$(runner_lib).a $(runner_lib).h &: $(foreach pkg,$(runner_src),$(wildcard $(pkg)/*.blood) $(pkg)) tools/blood.sh
	bash tools/blood.sh examples/runner $(runner_dir) runner standalone blood/atelier

.PHONY: runner-build runner-test
runner-build: $(runner_lib).a $(runner_lib).h
runner-test:
	bash tools/blood.sh examples/runner $(runner_dir) runner test blood/atelier

.PHONY: runner
runner_checks := tests/runner.cpp tests/runner_reference.hpp tests/runner_pixels.hpp tests/runner_queue.hpp tests/runner_stream.hpp platform/metal/stream.hpp platform/metal/packed.hpp platform/metal/probe.hpp $(runner_lib).a $(runner_lib).h
$(runner_dir)/check: $(runner_checks)
	$(compile) -I$(runner_dir) $< $(runner_lib).a -o $@
runner: $(runner_dir)/check
	$(runner_dir)/check $(runner_dir)

.PHONY: runner-cycle
runner-cycle: $(runner_dir)/check
	$(runner_dir)/check $(runner_dir) --cycle

.PHONY: runner-metal
runner-metal: runner-build
	MTL_DEBUG_LAYER=1 bash tools/metal-check.sh $(runner_dir) $(runner_dir)/metal runner

.PHONY: runner-stream runner-stream-metal
runner-stream: $(runner_dir)/check
	mkdir -p $(runner_dir)/stream
	$(runner_dir)/check $(runner_dir)/stream --stream
runner-stream-metal: runner-build
	MTL_DEBUG_LAYER=1 bash tools/metal-check.sh $(runner_dir) $(runner_dir)/metal-stream stream

.PHONY: runner-light
$(runner_dir)/light-check: $(runner_checks) tests/runner_light.hpp tests/runner_ground.hpp
	$(compile) -DALPINE_RUNNER_LIGHT -I$(runner_dir) $< $(runner_lib).a -o $@
runner-light: $(runner_dir)/light-check
	mkdir -p $(runner_dir)/light
	$(runner_dir)/light-check $(runner_dir)/light --light

.PHONY: runner-ground runner-ground-metal
runner-ground: $(runner_dir)/light-check
	mkdir -p $(runner_dir)/ground
	$(runner_dir)/light-check $(runner_dir)/ground --ground
runner-ground-metal: runner-build
	MTL_DEBUG_LAYER=1 bash tools/metal-check.sh $(runner_dir) $(runner_dir)/metal-ground ground
