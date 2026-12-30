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
