glint_dir := $(OUT)/glint
glint := $(glint_dir)/glint
glint_src := examples/glint blood/surface blood/atelier
glint_parts := examples/glint/parts
$(glint): $(foreach pkg,$(glint_src),$(wildcard $(pkg)/*.blood) $(pkg)) tools/blood.sh
	bash tools/blood.sh examples/glint $(glint_dir) glint exe blood/surface blood/atelier

.PHONY: glint-build glint-test glint-check glint glint-capture
glint-build: $(glint)
glint-test:
	bash tools/blood.sh examples/glint $(glint_dir) glint test blood/surface blood/atelier
glint-check: $(glint)
	$(glint) check $(glint_parts)/wood.part.json 48 80 0.03
	$(glint) check $(glint_parts)/metal.part.json 10 16 0.005
	$(glint) check $(glint_parts)/snow.part.json 20 32 0.01
	$(glint) check $(glint_parts)/glass.part.json 0 2000 0.005
glint: glint-check
	$(glint) render $(glint_parts) $(glint_dir)/gallery.ppm 20
glint-capture: $(glint)
	bash -o pipefail -c '$(glint) film $(glint_parts) | ffmpeg -nostdin -v error -threads 1 -f rawvideo -video_size 1280x720 -pix_fmt rgb24 -framerate 24 -i - -an -c:v libx264 -crf 17 -threads 1 -preset fast -filter_threads 1 -pix_fmt yuv420p -movflags +faststart -y $(glint_dir)/glint.mp4'
