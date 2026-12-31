eaves_dir := $(OUT)/eaves
eaves := $(eaves_dir)/eaves
eaves_deps := blood/kit blood/finish blood/surface blood/atelier examples/nook examples/workshop
eaves_inputs ?= examples/eaves/parts
eaves_palette ?= examples/workshop/parts/finishes.part.json
eaves_parts := $(addprefix $(eaves_dir)/,shell.kit roof.kit snow.kit finishes.kit)
$(eaves): $(foreach pkg,examples/eaves $(eaves_deps),$(wildcard $(pkg)/*.blood) $(pkg)) tools/blood.sh
	bash tools/blood.sh examples/eaves $(eaves_dir) eaves exe $(eaves_deps)
.PHONY: eaves eaves-draft eaves-check eaves-test eaves-build eaves-capture eaves-scan
eaves-build: $(eaves)
eaves-test:
	bash tools/blood.sh examples/eaves $(eaves_dir) eaves test $(eaves_deps)

# Explicit part dependencies. Snow follows pitch, a snow-only edit never writes the deck.
$(eaves_dir)/shell.kit: $(eaves_inputs)/shell.part.json examples/eaves/shell.blood blood/kit/brace.blood
$(eaves_dir)/roof.kit: $(eaves_inputs)/roof.part.json examples/eaves/roof.blood blood/kit/strip.blood
$(eaves_dir)/snow.kit: $(eaves_inputs)/snow.part.json $(eaves_inputs)/roof.part.json examples/eaves/roof.blood examples/eaves/snow.blood blood/kit/strip.blood
$(eaves_dir)/finishes.kit: $(eaves_palette) examples/workshop/finishes.blood
$(eaves_parts): $(eaves_dir)/%.kit: examples/eaves/main.blood blood/kit/assembly.blood blood/kit/profile.blood eaves-scan | $(eaves)
	@set -eu; mkdir -p "$(@D)"; tmp=$$(mktemp "$@.XXXXXXXX"); \
	trap 'rm -f "$$tmp" "$$tmp.input"' EXIT; \
	cat $(filter %.json,$^) > "$$tmp.input"; \
	if test -f "$@" && test -z "$(filter %.blood,$?)" && cmp -s "$$tmp.input" "$@.input"; then exit 0; fi; \
	$(eaves) part "$*" "$(firstword $(filter %.json,$^))" "$(eaves_inputs)/roof.part.json" "$$tmp"; \
	cat $(filter %.json,$^) | cmp - "$$tmp.input"; mv "$$tmp" "$@"; mv "$$tmp.input" "$@.input"

eaves-check: $(eaves_parts)
	$(eaves) check $^
eaves-draft: $(eaves_parts)
	$(eaves) preview $(eaves_dir)/draft.ppm 0 480 $^
eaves: $(eaves_parts)
	$(eaves) check $^
	$(eaves) preview $(eaves_dir)/front.ppm 0 1152 $^
	$(eaves) preview $(eaves_dir)/ridge.ppm 36 1152 $^
eaves-capture: $(eaves_parts)
	$(eaves) check $^
	bash -o pipefail -c '$(eaves) film $^ | ffmpeg -nostdin -v error -threads 1 -f rawvideo -video_size 832x468 -pix_fmt rgb24 -framerate 24 -i - -an -c:v libx264 -crf 17 -threads 1 -preset fast -filter_threads 1 -pix_fmt yuv420p -movflags +faststart -y $(eaves_dir)/eaves.mp4'

.PHONY: eaves-proof
eaves-proof: $(eaves)
	@set -eu; d=$$(mktemp -d "$${TMPDIR:-/tmp}/eaves.XXXXXXXX"); \
	trap 'rm -rf "$$d"' EXIT; \
	cp examples/eaves/parts/*.part.json "$$d/"; \
	draft() { $(MAKE) -s --no-print-directory eaves="$(eaves)" eaves_dir="$$d" eaves_inputs="$$d" eaves-draft; }; \
	save() { for id in shell roof snow finishes; do \
		cp -p "$$d/$$id.kit" "$$d/$$id.saved"; ls -i "$$d/$$id.kit" > "$$d/$$id.id"; \
	done; cp "$$d/draft.ppm" "$$d/last.ppm"; }; \
	unchanged() { for id in "$$@"; do \
		cmp "$$d/$$id.kit" "$$d/$$id.saved"; \
		ls -i "$$d/$$id.kit" | cmp - "$$d/$$id.id"; \
		test ! "$$d/$$id.kit" -nt "$$d/$$id.saved"; \
	done; }; \
	changed() { for id in "$$@"; do \
		if cmp -s "$$d/$$id.kit" "$$d/$$id.saved"; then echo "unchanged $$id"; exit 1; fi; \
	done; if cmp -s "$$d/last.ppm" "$$d/draft.ppm"; then echo 'edit invisible'; exit 1; fi; }; \
	draft; save; \
	$(eaves) preview "$$d/reverse.ppm" 0 480 "$$d/finishes.kit" "$$d/snow.kit" "$$d/roof.kit" "$$d/shell.kit"; \
	cmp "$$d/reverse.ppm" "$$d/draft.ppm"; \
	sed 's/"depth_mm": 236/"depth_mm": 340/' examples/eaves/parts/snow.part.json > "$$d/snow.part.json"; \
	touch -r "$$d/snow.kit" "$$d/snow.part.json"; draft; changed snow; unchanged shell roof finishes; \
	echo 'Snow changed alone'; save; \
	sed 's/"rise_mm": 216/"rise_mm": 264/' examples/eaves/parts/roof.part.json > "$$d/roof.part.json"; \
	touch -r "$$d/roof.kit" "$$d/roof.part.json"; draft; changed roof snow; unchanged shell finishes; \
	echo 'Pitch changed roof and snow'; save; \
	sed 's/"brace_drop_mm": 510/"brace_drop_mm": 825/' examples/eaves/parts/shell.part.json > "$$d/shell.part.json"; \
	touch -r "$$d/shell.kit" "$$d/shell.part.json"; draft; changed shell; unchanged roof snow finishes; \
	echo 'Braces changed alone'; save; \
	for id in shell snow; do \
		if test "$$id" = shell; then field=offset_mm; pair='post.left.*brace.left'; \
		else field=lift_mm; pair='cap.0.*cover.1'; fi; \
		for delta in 1 -1; do \
			sed "s/\"$$field\": 0/\"$$field\": $$delta/" examples/eaves/parts/$$id.part.json > "$$d/$$id.part.json"; \
			if draft 2>"$$d/error"; then exit 1; fi; \
			if test "$$delta" = 1; then expected='projected gap'; else expected=intersects; fi; \
			grep -E "$$pair" "$$d/error" | grep -F "$$expected"; cmp "$$d/last.ppm" "$$d/draft.ppm"; \
		done; cp "examples/eaves/parts/$$id.part.json" "$$d/"; \
	done
