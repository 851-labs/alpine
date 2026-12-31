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

arena_scope := $(arena_dir)/scope
$(arena_scope): $(foreach pkg,examples/arena/scope blood/atelier $(arena_packages),$(wildcard $(pkg)/*.blood) $(pkg)) tools/blood.sh
	bash tools/blood.sh examples/arena/scope $(arena_dir) scope exe examples/arena blood/atelier blood/net blood/sim

.PHONY: multiplayer-capture
multiplayer-capture: $(arena_scope) $(arena)
	$(arena) trace >$(arena_dir)/latency.json
	bash -o pipefail -c '$(arena_scope) $(arena_dir)/latency.json | ffmpeg -nostdin -v error -threads 1 -f rawvideo -video_size 960x540 -pix_fmt rgb24 -framerate 24 -i - -an -c:v libx264 -crf 18 -threads 1 -preset fast -pix_fmt yuv420p -movflags +faststart -y $(arena_dir)/latency.mp4'
