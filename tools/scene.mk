# Arguments: directory, option prefix, Blood runtime, window title,
# finish tick, playback seconds, preview tick.
define alpine_scene
.PHONY: $(1) $(1)-build $(1)-play $(1)-display-test $(1)-capture
$(1)-build:
	cmake -G Ninja -S examples/$(1) -B $(OUT)/$(1) -DCMAKE_BUILD_TYPE=Release $(if $(filter $(1)-play $(1)-display-test,$(MAKECMDGOALS)),-D$(2)_WINDOW=ON)
	cmake --build $(OUT)/$(1) --parallel 2
$(1): $(1)-build
	bash tools/blood.sh examples/$(1)/rules $(OUT)/$(1) $(3) test
	ctest --test-dir $(OUT)/$(1) --output-on-failure -V
$(1)-play: $(1)-build
	$(OUT)/$(1)/$(1)
$(1)-display-test: $(1)-build
	bash tests/scene_display.sh $(OUT)/$(1)/$(1) $(4) $(5) $(6)
$(1)-capture: $(1)-build
	bash tools/scene-capture.sh $(OUT)/$(1) $(1) $(7)
endef
