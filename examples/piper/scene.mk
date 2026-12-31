piper_dir := $(OUT)/piper
piper_parts := examples/piper/parts
tail := $(piper_dir)/tail
band := $(piper_dir)/band
piper := $(piper_dir)/piper.json

$(tail): $(wildcard examples/piper/tail/*.blood blood/atelier/*.blood) examples/piper/tail blood/atelier tools/blood.sh
	bash tools/blood.sh examples/piper/tail $(piper_dir) tail exe blood/atelier

$(piper_dir)/body/brush.part.json: $(tail)
	mkdir -p $(piper_dir)/body
	$(tail) $@

$(piper): $(atelier) $(piper_dir)/gear/clasp.part.json $(piper_dir)/body/brush.part.json $(wildcard $(piper_parts)/*.part.json) $(piper_parts)
	$(atelier) compose $@ $(piper_parts) $(piper_dir)/body $(piper_dir)/gear

.PHONY: piper-build
piper-build: $(piper)

$(band): $(wildcard examples/piper/band/*.blood blood/atelier/*.blood) examples/piper/band blood/atelier tools/blood.sh
	bash tools/blood.sh examples/piper/band $(piper_dir) band exe blood/atelier

$(piper_dir)/gear/clasp.part.json: $(band)
	mkdir -p $(piper_dir)/gear
	$(band) $@

$(piper_dir)/proof: $(wildcard examples/piper/proof/*.blood blood/atelier/*.blood) examples/piper/proof blood/atelier tools/blood.sh
	bash tools/blood.sh examples/piper/proof $(piper_dir) proof exe blood/atelier

.PHONY: piper piper-capture piper-still
piper: $(piper) $(piper_dir)/proof
	@set -eu; scratch=$$(mktemp -d "$${TMPDIR:-/tmp}/piper.XXXXXXXX"); \
	trap 'rm -rf -- "$$scratch"' EXIT; \
	$(tail) "$$scratch/loose.json" 0.0; \
	$(piper_dir)/proof $(atelier) $(piper) $(piper_dir)/body $(piper_dir)/gear "$$scratch"

piper-still: $(piper)
	$(atelier) measure $(piper) 97 >$(piper_dir)/report.json
	$(atelier) preview $(piper) $(piper_dir)/piper.ppm 44 12 8.25 >$(piper_dir)/pose.json
	ffmpeg -nostdin -v error -threads 1 -i $(piper_dir)/piper.ppm -threads 1 -compression_level 9 -pix_fmt rgb24 -y $(piper_dir)/piper.png

piper-capture: piper-still
	bash -o pipefail -c '$(atelier) film $(piper) 97 9 8.25 | ffmpeg -nostdin -v error -threads 1 -f rawvideo -video_size 720x640 -pix_fmt rgb24 -framerate 24 -i - -an -c:v libx264 -crf 18 -threads 1 -preset fast -pix_fmt yuv420p -movflags +faststart -y $(piper_dir)/piper.mp4'

.PHONY: piper-section
piper-section: $(piper) $(piper_dir)/proof
	@set -eu; scratch=$$(mktemp -d "$${TMPDIR:-/tmp}/sections.XXXXXXXX"); \
	trap 'rm -rf -- "$$scratch"' EXIT; \
	$(tail) "$$scratch/loose.json" 0.0; \
	$(piper_dir)/proof fixture $(piper) "$$scratch/loose.json" "$$scratch/before.json"; \
	for variant in before after; do \
	    source=$(piper); if test "$$variant" = before; then source="$$scratch/before.json"; fi; \
	    $(atelier) section "$$source" 97 inner.wall z "$$scratch/section.ppm"; \
	    ffmpeg -v error -nostdin -threads 1 -i "$$scratch/section.ppm" -threads 1 -compression_level 9 -pix_fmt rgb24 -y "$(piper_dir)/$$variant.png"; \
	done
