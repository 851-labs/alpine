arena_dir := $(OUT)/multiplayer
arena := $(arena_dir)/arena
arena_packages := examples/arena blood/net blood/sim
$(arena): $(foreach pkg,$(arena_packages),$(wildcard $(pkg)/*.blood) $(pkg)) tools/blood.sh
	bash tools/blood.sh examples/arena $(arena_dir) arena exe blood/net blood/sim

.PHONY: multiplayer-build multiplayer-test
multiplayer-build: $(arena)
multiplayer-test:
	bash tools/blood.sh examples/arena $(arena_dir) arena test blood/net blood/sim

.PHONY: multiplayer
multiplayer: $(arena)
	$(arena) demo

.PHONY: multiplayer-latency
multiplayer-latency: $(arena)
	$(arena) latency
