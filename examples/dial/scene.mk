dial_dir := $(OUT)/dial
dial := $(dial_dir)/dial
dial_src := examples/dial blood/surface blood/atelier
$(dial): $(foreach pkg,$(dial_src),$(wildcard $(pkg)/*.blood) $(pkg)) tools/blood.sh
	bash tools/blood.sh examples/dial $(dial_dir) dial exe blood/surface blood/atelier

.PHONY: dial dial-build dial-test dial-capture
dial-build: $(dial)
dial-test:
	bash tools/blood.sh examples/dial $(dial_dir) dial test blood/surface blood/atelier
dial: $(dial)
	$(dial) check
	$(dial) render 0 $(dial_dir)/exterior.ppm
	$(dial) render 60 $(dial_dir)/threshold.ppm
	$(dial) render 96 $(dial_dir)/room.ppm
dial-capture: $(dial)
	$(dial) check
	bash -o pipefail -c '$(dial) film | ffmpeg -nostdin -v error -threads 1 -f rawvideo -video_size 1024x512 -pix_fmt rgb24 -framerate 24 -i - -an -c:v libx264 -crf 16 -threads 1 -preset fast -filter_threads 1 -pix_fmt yuv420p -movflags +faststart -y $(dial_dir)/dial.mp4'
