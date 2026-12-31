lantern_dir := $(OUT)/lantern
lantern := $(lantern_dir)/lantern
lantern_deps := blood/room blood/kit blood/finish blood/glazing blood/surface blood/atelier examples/nook examples/workshop examples/eaves
lantern_inputs ?= examples/lantern/parts
lantern_asset := $(lantern_dir)/house.json
lantern_parts := $(addprefix $(lantern_dir)/,roof.kit snow.kit shell.kit window.kit entry.kit finishes.kit)
$(lantern): $(foreach pkg,examples/lantern $(lantern_deps),$(wildcard $(pkg)/*.blood) $(pkg)) tools/blood.sh
	bash tools/blood.sh examples/lantern $(lantern_dir) lantern exe $(lantern_deps)
.PHONY: lantern lantern-build lantern-test lantern-draft lantern-capture lantern-play lantern-scan lantern-bake
lantern-build: $(lantern)
lantern-test:
	bash tools/blood.sh examples/lantern $(lantern_dir) lantern test $(lantern_deps)

$(lantern_dir)/snow.kit: $(lantern_inputs)/roof.part.json
$(lantern_parts): $(lantern_dir)/%.kit: $(lantern_inputs)/%.part.json lantern-scan | $(lantern)
	@set -eu; if test -f "$@" && ! test "$(lantern)" -nt "$@" && \
		cat $(sort $(filter %.json,$^)) | cmp -s - "$@.input"; then exit 0; fi; \
	mkdir -p "$(@D)"; tmp=$$(mktemp "$@.XXXXXXXX"); \
	trap 'rm -f "$$tmp" "$$tmp.input"' EXIT; \
	cat $(sort $(filter %.json,$^)) >"$$tmp.input"; \
	$(lantern) part "$*" "$(lantern_inputs)/$*.part.json" "$(lantern_inputs)/roof.part.json" "$$tmp"; \
	cat $(sort $(filter %.json,$^)) | cmp - "$$tmp.input"; \
	mv "$$tmp" "$@"; mv "$$tmp.input" "$@.input"

# Publish one checked file. A rejected edit leaves the last playable version intact.
$(lantern_asset): $(lantern_parts) lantern-scan | $(lantern)
	@set -eu; tmp=$$(mktemp "$@.XXXXXXXX"); trap 'rm -f "$$tmp"' EXIT; \
	$(lantern) bake "$$tmp" $(lantern_parts); \
	cmp -s "$$tmp" "$@" || mv "$$tmp" "$@"
lantern-bake: $(lantern_asset)
lantern: $(lantern_asset)
	$(lantern) check $<
lantern-draft: $(lantern_asset)
	$(lantern) frame $< 0 480 $(lantern_dir)/draft.ppm
lantern-play: $(lantern_asset)
	@bash examples/lantern/play.sh "$(lantern)" "$<"
lantern-capture: $(lantern_asset)
	bash -o pipefail -c '$(lantern) film $< | ffmpeg -nostdin -v error -threads 1 -f rawvideo -video_size 768x432 -pix_fmt rgb24 -framerate 24 -i - -an -c:v libx264 -crf 17 -threads 1 -preset fast -filter_threads 1 -pix_fmt yuv420p -movflags +faststart -y $(lantern_dir)/lantern.mp4'

.PHONY: lantern-proof
lantern-proof: $(lantern)
	+bash examples/lantern/proof.sh "$(lantern)" "$(MAKE)"
