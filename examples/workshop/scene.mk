workshop_dir := $(OUT)/workshop
workshop := $(workshop_dir)/workshop
workshop_deps := blood/kit blood/finish blood/surface blood/atelier examples/nook
workshop_inputs ?= examples/workshop/parts
workshop_parts := $(addprefix $(workshop_dir)/,shell.kit window.kit finishes.kit)
$(workshop): $(foreach pkg,examples/workshop $(workshop_deps),$(wildcard $(pkg)/*.blood) $(pkg)) tools/blood.sh
	bash tools/blood.sh examples/workshop $(workshop_dir) workshop exe $(workshop_deps)

.PHONY: workshop-build workshop-test workshop workshop-capture
workshop-build: $(workshop)
workshop-test:
	bash tools/blood.sh examples/workshop $(workshop_dir) workshop test $(workshop_deps)

# Even two successive edits on a one-second filesystem must be noticed.
# Only bake a new part when its input changed or the recipe was updated.
.PHONY: workshop-scan
$(workshop_dir)/window.kit: blood/kit/window.blood
$(workshop_dir)/%.kit: $(workshop_inputs)/%.part.json examples/workshop/%.blood examples/workshop/main.blood blood/kit/assembly.blood blood/finish/tile.blood workshop-scan | $(workshop)
	@set -eu; \
	if test -f "$@" && test -z "$(filter %.blood,$?)" && cmp -s "$<" "$@.input"; then exit 0; fi; \
	mkdir -p "$(@D)"; tmp=$$(mktemp "$@.XXXXXXXX"); \
	trap 'rm -f "$$tmp" "$$tmp.input"' EXIT; \
	cp "$<" "$$tmp.input"; $(workshop) part $* "$<" "$$tmp"; \
	cmp "$<" "$$tmp.input"; mv "$$tmp" "$@"; mv "$$tmp.input" "$@.input"
.PHONY: workshop-draft workshop-check workshop-proof
workshop-check: $(workshop_parts)
	$(workshop) check $^
workshop-draft: $(workshop_parts)
	$(workshop) preview $(workshop_dir)/draft.ppm 0 480 $^
workshop: $(workshop_parts)
	$(workshop) check $^
	$(workshop) preview $(workshop_dir)/corner.ppm 0 1152 $^
	$(workshop) preview $(workshop_dir)/sill.ppm 48 1152 $^

workshop-capture: $(workshop_parts)
	$(workshop) check $^
	bash -o pipefail -c '$(workshop) film $^ | ffmpeg -nostdin -v error -threads 1 -f rawvideo -video_size 960x540 -pix_fmt rgb24 -framerate 24 -i - -an -c:v libx264 -crf 17 -threads 1 -preset fast -filter_threads 1 -pix_fmt yuv420p -movflags +faststart -y $(workshop_dir)/workshop.mp4'

# Exercise the Make graph, failure exits and last good image on disposable copies.
workshop-proof: $(workshop)
	@set -eu; d=$$(mktemp -d "$${TMPDIR:-/tmp}/workshop.XXXXXXXX"); \
	trap 'rm -rf "$$d"' EXIT; \
	cp $(workshop_inputs)/*.part.json "$$d/"; \
	draft() { $(MAKE) -s --no-print-directory workshop="$(workshop)" workshop_dir="$$d" workshop_inputs="$$d" workshop-draft; }; \
	draft; \
	$(workshop) preview "$$d/reverse.ppm" 0 480 "$$d"/finishes.kit "$$d"/window.kit "$$d"/shell.kit; \
	cmp "$$d"/draft.ppm "$$d"/reverse.ppm; \
	for id in shell window finishes; do \
		cp "$$d"/draft.ppm "$$d"/before.ppm; \
		for part in shell window finishes; do cp -p "$$d/$$part.kit" "$$d/$$part.saved"; ls -i "$$d/$$part.kit" > "$$d/$$part.id"; done; \
		sed -e 's/"snow_mm": 245/"snow_mm": 385/' -e 's/"sill_projection_mm": 360/"sill_projection_mm": 465/' \
			-e 's/"x": 32, "y": 153, "z": 150/"x": 175, "y": 57, "z": 40/' \
			"$(workshop_inputs)/$$id.part.json" > "$$d/$$id.part.json"; \
		touch -r "$$d/$$id.kit" "$$d/$$id.part.json"; \
		draft; \
		! cmp -s "$$d/$$id.saved" "$$d/$$id.kit" || exit 1; \
		! cmp -s "$$d"/before.ppm "$$d"/draft.ppm || exit 1; \
		for part in shell window finishes; do \
			if test "$$part" != "$$id"; then \
				cmp "$$d/$$part.kit" "$$d/$$part.saved"; \
				ls -i "$$d/$$part.kit" | cmp - "$$d/$$part.id"; \
				test ! "$$d/$$part.kit" -nt "$$d/$$part.saved"; \
			fi; \
		done; \
		echo "$$id changed the preview and only its own kit"; \
	done; \
	cp "$$d"/draft.ppm "$$d"/last.ppm; \
	for fault in 799 801; do \
		sed "s/\"sill_mm\": 800/\"sill_mm\": $$fault/" $(workshop_inputs)/shell.part.json > "$$d"/shell.part.json; \
		touch -r "$$d/shell.kit" "$$d/shell.part.json"; \
		if draft 2>"$$d/error"; then exit 1; fi; \
		if test "$$fault" = 799; then expected='wall.below to window.part.json window.base on y gap 1 mm'; \
		else expected='wall.below intersects window.part.json window.base by 2740 x 1 x 160 mm'; fi; \
		grep -F "shell.part.json $$expected" "$$d/error"; \
		cmp "$$d"/last.ppm "$$d"/draft.ppm; \
	done
