pane_dir := $(OUT)/pane
pane := $(pane_dir)/pane
pane_glass := examples/nook/parts/glass.part.json
pane_deps := blood/glazing examples/nook blood/finish blood/surface blood/atelier
$(pane): $(foreach pkg,examples/pane $(pane_deps),$(wildcard $(pkg)/*.blood) $(pkg)) tools/blood.sh
	bash tools/blood.sh examples/pane $(pane_dir) pane exe $(pane_deps)
.PHONY: pane pane-test pane-build pane-capture
pane-build: $(pane)
pane-test:
	bash tools/blood.sh examples/pane $(pane_dir) pane test $(pane_deps)
pane: $(pane)
	$(pane) check $(pane_glass)
	$(pane) render $(pane_glass) 24 $(pane_dir)/sun.ppm
	$(pane) render $(pane_glass) 72 $(pane_dir)/shade.ppm
	$(pane) render $(pane_glass) 48 $(pane_dir)/oblique.ppm
pane-capture: $(pane)
	$(pane) check $(pane_glass)
	bash -o pipefail -c '$(pane) film $(pane_glass) | ffmpeg -nostdin -v error -threads 1 -f rawvideo -video_size 1152x576 -pix_fmt rgb24 -framerate 24 -i - -an -c:v libx264 -crf 17 -threads 1 -preset fast -filter_threads 1 -pix_fmt yuv420p -movflags +faststart -y $(pane_dir)/pane.mp4'
