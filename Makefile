OUT ?= build
CXXFLAGS ?= -O2
compile = $(CXX) $(CPPFLAGS) $(CXXFLAGS) -std=c++17 -Wall -Wextra -UNDEBUG -Iinclude -I$(OUT) -Iexamples/orbit
rules = examples/orbit/rules
blood = bash tools/blood.sh $(rules) $(OUT) orbit_rt
game = $(OUT)/axis_rt.h $(OUT)/axis_rt.a examples/orbit/game.hpp include/alpine/world.hpp $(OUT)/orbit_rt.h $(OUT)/orbit_rt.a

.PHONY: test core rules play display-test screenshot-test screenshots
test: core rules $(OUT)/replay
	$(OUT)/replay
core: $(OUT)/world $(OUT)/character $(OUT)/capsule $(OUT)/collision $(OUT)/raster
	$(OUT)/world
	$(OUT)/collision
	$(OUT)/capsule
	$(OUT)/character
	$(OUT)/raster
rules:
	bash tools/blood.sh blood/input $(OUT) axis_rt test
	$(blood) test
play: $(OUT)/orbit
	$(OUT)/orbit
display-test: $(OUT)/orbit screenshot-test
	OUT="$(OUT)" bash tools/display-test.sh
screenshot-test:
	python3 tests/screenshots.py
screenshots: $(OUT)/orbit relay-window tideway-build
	OUT="$(OUT)" bash tools/display-test.sh docs/orbit.png
	OUT="$(OUT)" bash tools/display-test.sh --relay docs/relay.png
	bash tools/tideway-capture.sh $(OUT)/tideway --still
	cp $(OUT)/tideway/tideway.png docs/tideway.png
	python3 tests/screenshots.py

$(OUT):
	mkdir -p $@
$(OUT)/raster: tests/raster.cpp include/alpine/raster.hpp include/alpine/space.hpp | $(OUT)
	$(compile) $< -o $@
$(OUT)/character: tests/character.cpp include/alpine/character.hpp include/alpine/terrain.hpp include/alpine/history.hpp include/alpine/collision.hpp include/alpine/space.hpp | $(OUT)
	$(compile) $< -o $@
$(OUT)/capsule: tests/capsule.cpp include/alpine/collision.hpp include/alpine/space.hpp | $(OUT)
	$(compile) $< -o $@
$(OUT)/collision: tests/collision.cpp include/alpine/collision.hpp include/alpine/space.hpp | $(OUT)
	$(compile) $< -o $@
$(OUT)/world: tests/world.cpp include/alpine/world.hpp include/alpine/history.hpp | $(OUT)
	$(compile) $< -o $@
$(OUT)/orbit_rt.h $(OUT)/orbit_rt.a &: $(wildcard $(rules)/*.blood) $(rules) tools/blood.sh | $(OUT)
	$(blood)
$(OUT)/replay: tests/orbit.cpp include/alpine/history.hpp $(game)
	$(compile) $< $(OUT)/orbit_rt.a $(OUT)/axis_rt.a -o $@
$(OUT)/orbit: examples/orbit/main.cpp examples/common/font.hpp include/alpine/x11.hpp $(game)
	$(compile) $< $(OUT)/orbit_rt.a $(OUT)/axis_rt.a -lX11 -o $@
$(OUT)/axis_rt.h $(OUT)/axis_rt.a &: $(wildcard blood/input/*.blood) blood/input tools/blood.sh | $(OUT)
	bash tools/blood.sh blood/input $(OUT) axis_rt

.PHONY: plan relay relay-window relay-play demo
plan:
	python3 tools/features.py check --root examples/relay/features --target relay
relay:
	cmake -G Ninja -S examples/relay -B $(OUT)/relay -DCMAKE_BUILD_TYPE=Release
	cmake --build $(OUT)/relay --target relay_trace --parallel 2
	ctest --test-dir $(OUT)/relay -R '^relay.rules' --output-on-failure
	python3 tools/features.py verify --root examples/relay/features --target relay --ticks 1420 $(OUT)/relay/relay_trace
relay-window:
	cmake -G Ninja -S examples/relay -B $(OUT)/relay -DRELAY_WINDOW=ON -DCMAKE_BUILD_TYPE=Release
	cmake --build $(OUT)/relay --target relay_play --parallel 2
relay-play: relay-window
	$(OUT)/relay/relay_play
demo:
	python3 tests/feature_tools.py
	python3 tests/team_demo.py

.PHONY: tideway tideway-build tideway-play tideway-display-test tideway-capture
tideway-build:
	cmake -G Ninja -S examples/tideway -B $(OUT)/tideway -DCMAKE_BUILD_TYPE=Release $(window)
	cmake --build $(OUT)/tideway --parallel 2
tideway: tideway-build
	bash tools/blood.sh examples/tideway/rules $(OUT)/tideway tide_rt test
	ctest --test-dir $(OUT)/tideway --output-on-failure -V
tideway-play tideway-display-test: window = -DTIDEWAY_WINDOW=ON
tideway-play: tideway-build
	$(OUT)/tideway/tideway
tideway-display-test: tideway-build
	bash tests/tideway_display.sh $(OUT)/tideway/tideway
tideway-capture: tideway-build
	bash tools/tideway-capture.sh $(OUT)/tideway
