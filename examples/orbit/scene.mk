sim_dir := $(OUT)/sim
parity := $(sim_dir)/parity
parity_packages := examples/orbit/parity blood/sim examples/orbit/rules blood/input
$(parity): $(foreach pkg,$(parity_packages),$(wildcard $(pkg)/*.blood) $(pkg)) tools/blood.sh
	bash tools/blood.sh examples/orbit/parity $(sim_dir) parity exe blood/sim examples/orbit/rules blood/input

.PHONY: sim-test parity
sim-test:
	bash tools/blood.sh blood/sim $(sim_dir) sim test
parity: $(parity) $(OUT)/replay sim-test
	$(parity) $(OUT)/replay
