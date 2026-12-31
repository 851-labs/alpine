atelier_dir := $(OUT)/atelier
atelier := $(atelier_dir)/atelier
beacon_parts := examples/beacon/parts
beacon_proof := $(atelier_dir)/proof

.PHONY: atelier atelier-test beacon beacon-capture
atelier: $(atelier)
$(atelier): $(wildcard blood/atelier/*.blood) blood/atelier tools/blood.sh
	bash tools/blood.sh blood/atelier $(atelier_dir) atelier exe

$(beacon_proof): $(wildcard examples/beacon/proof/*.blood) examples/beacon/proof tools/blood.sh
	bash tools/blood.sh examples/beacon/proof $(atelier_dir) proof exe

atelier-test:
	bash tools/blood.sh blood/atelier $(atelier_dir) atelier test

beacon: $(atelier) $(beacon_proof) atelier-test
	@set -eu; scratch=$$(mktemp -d "$${TMPDIR:-/tmp}/beacon.XXXXXXXX"); \
	trap 'rm -rf -- "$$scratch"' EXIT; \
	$(beacon_proof) $(atelier) $(beacon_parts) "$$scratch"

beacon-capture: $(atelier)
	$(atelier) bake $(beacon_parts) $(atelier_dir)/beacon.json
	$(atelier) audit $(atelier_dir)/beacon.json 131
	$(atelier) preview $(atelier_dir)/beacon.json $(atelier_dir)/beacon.ppm 60 18 >$(atelier_dir)/pose.json
	ffmpeg -nostdin -v error -threads 1 -i $(atelier_dir)/beacon.ppm -threads 1 -compression_level 9 -pix_fmt rgb24 -y $(atelier_dir)/beacon.png
	bash -o pipefail -c '$(atelier) film $(atelier_dir)/beacon.json 131 | ffmpeg -nostdin -v error -threads 1 -f rawvideo -video_size 720x640 -pix_fmt rgb24 -framerate 24 -i - -an -c:v libx264 -crf 18 -threads 1 -preset fast -pix_fmt yuv420p -movflags +faststart -y $(atelier_dir)/beacon.mp4'

wing := $(atelier_dir)/wing
sails := $(atelier_dir)/sail
rotor := examples/beacon/rotor
flight := $(atelier_dir)/flight.json

$(wing): $(wildcard examples/beacon/wing/*.blood blood/atelier/*.blood) examples/beacon/wing blood/atelier tools/blood.sh
	bash tools/blood.sh examples/beacon/wing $(atelier_dir) wing exe blood/atelier
$(sails)/sails.part.json: $(wing)
	mkdir -p $(sails)
	$(wing) $@

.PHONY: beacon-kits flight-capture
beacon-kits: $(atelier) $(beacon_proof) $(sails)/sails.part.json
	@set -eu; scratch=$$(mktemp -d "$${TMPDIR:-/tmp}/kits.XXXXXXXX"); \
	trap 'rm -rf -- "$$scratch"' EXIT; \
	$(beacon_proof) $(atelier) $(beacon_parts) $(sails) $(rotor) "$$scratch"

flight-capture: $(atelier) $(sails)/sails.part.json
	$(atelier) compose $(flight) $(beacon_parts) $(sails) $(rotor)
	$(atelier) audit $(flight) 131
	bash -o pipefail -c '$(atelier) film $(flight) 131 180 9.8 | ffmpeg -nostdin -v error -threads 1 -f rawvideo -video_size 720x640 -pix_fmt rgb24 -framerate 24 -i - -an -c:v libx264 -crf 18 -threads 1 -preset fast -pix_fmt yuv420p -movflags +faststart -y $(atelier_dir)/flight.mp4'

crosswind := $(atelier_dir)/crosswind
pilot := $(crosswind)/pilot
flight_parts := $(wildcard $(beacon_parts)/*.part.json $(rotor)/*.part.json)

$(pilot): $(wildcard examples/beacon/pilot/*.blood blood/atelier/*.blood blood/sim/*.blood) examples/beacon/pilot blood/atelier blood/sim tools/blood.sh
	bash tools/blood.sh examples/beacon/pilot $(crosswind) pilot exe blood/atelier blood/sim

$(crosswind)/flight.json: $(atelier) $(sails)/sails.part.json $(flight_parts) $(beacon_parts) $(rotor)
	mkdir -p $(crosswind)
	$(atelier) compose $@ $(beacon_parts) $(sails) $(rotor)
$(crosswind)/%.json: examples/beacon/%.json
	mkdir -p $(crosswind)
	cp $< $@

.PHONY: crosswind crosswind-bundle crosswind-still crosswind-capture
crosswind-bundle: $(pilot) $(crosswind)/flight.json $(crosswind)/inputs.json $(crosswind)/route.json

crosswind: crosswind-bundle
	@set -eu; scratch=$$(mktemp -d "$${TMPDIR:-/tmp}/pilot.XXXXXXXX"); \
	trap 'rm -rf -- "$$scratch"' EXIT; \
	cp $(pilot) $(crosswind)/flight.json $(crosswind)/route.json $(crosswind)/inputs.json "$$scratch/"; \
	(cd "$$scratch" && env -i PATH=. ./pilot check && env -i PATH=. ./pilot recovery)

crosswind-still: crosswind-bundle
	bash -o pipefail -c 'cd $(crosswind) && ./pilot frame 63 | ffmpeg -nostdin -v error -threads 1 -f image2pipe -i - -frames:v 1 -pix_fmt rgb24 -threads 1 -compression_level 9 -y ../crosswind.png'

crosswind-capture: crosswind-still
	bash -o pipefail -c 'cd $(crosswind) && ./pilot film | ffmpeg -nostdin -v error -threads 1 -f rawvideo -video_size 800x450 -pix_fmt rgb24 -framerate 24 -i - -an -c:v libx264 -crf 18 -threads 1 -preset fast -pix_fmt yuv420p -movflags +faststart -y ../crosswind.mp4'

.PHONY: crosswind-recovery
crosswind-recovery: crosswind
	bash -o pipefail -c 'cd $(crosswind) && ./pilot compare | ffmpeg -nostdin -v error -threads 1 -f rawvideo -video_size 1120x500 -pix_fmt rgb24 -framerate 24 -i - -an -c:v libx264 -crf 19 -threads 1 -preset fast -pix_fmt yuv420p -movflags +faststart -y ../recovery.mp4'
