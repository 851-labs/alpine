stride_dir := $(OUT)/stride
stride := $(stride_dir)/stride
stride_src := examples/stride blood/atelier
$(stride): $(foreach pkg,$(stride_src),$(wildcard $(pkg)/*.blood) $(pkg)) tools/blood.sh
	bash tools/blood.sh examples/stride $(stride_dir) stride exe blood/atelier

.PHONY: stride stride-build stride-test stride-capture stride-footing
stride-build: $(stride)
stride-test:
	bash tools/blood.sh examples/stride $(stride_dir) stride test blood/atelier
stride: $(stride) $(OUT)/piper/piper.json
	$(stride) check $(OUT)/piper/piper.json $(stride_dir)
stride-footing: stride $(footing)
	bash -o pipefail -c '$(stride) contacts $(stride_dir)/after.json | $(footing) check -'
stride-capture: stride
	bash -o pipefail -c '$(stride) film $(stride_dir)/before.json $(stride_dir)/after.json | ffmpeg -nostdin -v error -threads 1 -f rawvideo -video_size 1920x1080 -pix_fmt rgb24 -framerate 24 -i - -an -vf scale=1280:720:flags=lanczos -filter_threads 1 -c:v libx264 -crf 17 -threads 1 -preset fast -pix_fmt yuv420p -movflags +faststart -y $(stride_dir)/stride.mp4'
