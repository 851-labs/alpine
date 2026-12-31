nook_dir := $(OUT)/nook
nook := $(nook_dir)/nook
nook_parts := examples/nook/parts
nook_packages := examples/nook blood/finish blood/surface blood/atelier
$(nook): $(foreach pkg,$(nook_packages),$(wildcard $(pkg)/*.blood) $(pkg)) tools/blood.sh
	bash tools/blood.sh examples/nook $(nook_dir) nook exe blood/finish blood/surface blood/atelier

.PHONY: nook-build nook-test
nook-build: $(nook)
nook-test:
	bash tools/blood.sh examples/nook $(nook_dir) nook test blood/finish blood/surface blood/atelier

nook_names := wood metal glass snow
nook_maps := $(foreach id,$(nook_names),$(foreach channel,base normal orm,$(nook_dir)/$(id)-$(channel).ppm))
.PHONY: nook nook-check nook-capture nook-maps nook-compare $(addprefix nook-,$(nook_names))
nook: nook-check
	$(nook) render $(nook_parts) $(nook_dir)/left.ppm 0
	$(nook) render $(nook_parts) $(nook_dir)/right.ppm 48
nook-check: $(nook)
	$(nook) check $(nook_parts)/wood.part.json 0.0002 0.10 0.008
	$(nook) check $(nook_parts)/snow.part.json 0.0002 0.04 0.002
	$(nook) check $(nook_parts)/metal.part.json 0.0002 0.05 0.008
	$(nook) check $(nook_parts)/glass.part.json 0.0002 0.02 0.002

nook-maps: $(nook_maps)
$(addprefix nook-,$(nook_names)): nook-%: $(nook_dir)/%-base.ppm $(nook_dir)/%-normal.ppm $(nook_dir)/%-orm.ppm $(nook_dir)/%-panel.ppm

$(nook_dir)/%-panel.ppm: $(nook_parts)/%.part.json $(nook)
	$(nook) panel $< $@
$(nook_dir)/%-base.ppm: $(nook_parts)/%.part.json $(nook)
	$(nook) bake $< base 512 $@
$(nook_dir)/%-normal.ppm: $(nook_parts)/%.part.json $(nook)
	$(nook) bake $< normal 512 $@
$(nook_dir)/%-orm.ppm: $(nook_parts)/%.part.json $(nook)
	$(nook) bake $< orm 512 $@

nook-compare: $(nook_dir)/wood-panel.ppm $(nook_dir)/snow-panel.ppm
	$(nook) crop examples/glint/parts/wood.part.json $(nook_dir)/wood-crop.ppm
	$(nook) crop examples/glint/parts/snow.part.json $(nook_dir)/snow-crop.ppm
	@code=0; $(nook) baseline examples/glint/parts/wood.part.json 0.0002 0.10 0.008 || code=$$?; test "$$code" = 1
	@code=0; $(nook) baseline examples/glint/parts/snow.part.json 0.0002 0.04 0.002 || code=$$?; test "$$code" = 1

nook-capture: $(nook)
	bash -o pipefail -c '$(nook) film $(nook_parts) | ffmpeg -nostdin -v error -threads 1 -f rawvideo -video_size 1152x648 -pix_fmt rgb24 -framerate 24 -i - -an -c:v libx264 -crf 17 -threads 1 -preset fast -filter_threads 1 -pix_fmt yuv420p -movflags +faststart -y $(nook_dir)/nook.mp4'

transfer_dir := $(OUT)/transfer
transfer := $(transfer_dir)/transfer
transfer_deps := blood/finish blood/surface blood/atelier
$(transfer): $(foreach pkg,blood/transfer $(transfer_deps),$(wildcard $(pkg)/*.blood) $(pkg)) tools/blood.sh
	bash tools/blood.sh blood/transfer $(transfer_dir) transfer exe $(transfer_deps)

.PHONY: transfer-build transfer-test nook-transfer
transfer-build: $(transfer)
transfer-test:
	bash tools/blood.sh blood/transfer $(transfer_dir) transfer test $(transfer_deps)

nook-transfer: $(transfer) $(nook_dir)/wood-base.ppm $(nook_dir)/wood-normal.ppm $(nook_dir)/wood-orm.ppm
	$(transfer) $(nook_parts)/wood.part.json 512 $(filter %.ppm,$^)
