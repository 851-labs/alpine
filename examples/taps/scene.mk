taps_dir := $(OUT)/taps
taps_src := examples/taps blood/audio
$(taps_dir)/taps: $(foreach pkg,$(taps_src),$(wildcard $(pkg)/*.blood) $(pkg)) tools/blood.sh
	bash tools/blood.sh examples/taps $(taps_dir) taps exe blood/audio

.PHONY: taps taps-test
taps-test:
	bash tools/blood.sh examples/taps $(taps_dir) taps test blood/audio
taps: $(taps_dir)/taps
	$(taps_dir)/taps >$(taps_dir)/effects.s16le
	test "$$(wc -c <$(taps_dir)/effects.s16le)" -eq 192000
