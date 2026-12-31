seedlight_dir := $(OUT)/seedlight
seedlight_packages := examples/seedlight/scrub examples/seedlight blood/atelier
$(seedlight_dir)/scrub: $(foreach pkg,$(seedlight_packages),$(wildcard $(pkg)/*.blood) $(pkg)) tools/blood.sh
	bash tools/blood.sh examples/seedlight/scrub $(seedlight_dir) scrub exe examples/seedlight blood/atelier

.PHONY: seedlight-test seedlight-inspect
seedlight-test:
	bash tools/blood.sh examples/seedlight $(seedlight_dir) seedlight test blood/atelier
seedlight-inspect: $(seedlight_dir)/scrub
	$(seedlight_dir)/scrub inspect 72 96

.PHONY: seedlight-wasm
seedlight-wasm:
	bash tools/blood.sh examples/seedlight $(seedlight_dir) seedlight wasm blood/atelier
	node tests/seedlight-wasm.mjs $(seedlight_dir)/seedlight.wasm
	node tests/seedlight-shot.mjs $(seedlight_dir)/seedlight.wasm
	node tests/seedlight-pcm.mjs $(seedlight_dir)/seedlight.wasm
