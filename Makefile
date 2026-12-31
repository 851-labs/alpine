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
screenshots: piper-section piper-still crosswind-still beacon-capture $(OUT)/orbit relay-window tideway-build skyferry-build
	OUT="$(OUT)" bash tools/display-test.sh docs/orbit.png
	OUT="$(OUT)" bash tools/display-test.sh --relay docs/relay.png
	bash tools/tideway-capture.sh $(OUT)/tideway --still
	cp $(OUT)/tideway/tideway.png docs/tideway.png
	bash tools/scene-capture.sh $(OUT)/skyferry skyferry 237 --still
	cp $(OUT)/skyferry/skyferry.png docs/skyferry.png
	cp $(OUT)/atelier/beacon.png docs/beacon.png
	cp $(OUT)/atelier/crosswind.png docs/crosswind.png
	cp $(OUT)/piper/piper.png docs/piper.png
	cp $(OUT)/piper/after.png docs/section.png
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

# Scene targets are owned by their example directories.
include tools/scene.mk
include $(wildcard examples/*/scene.mk)

# Native host contract. The portable Blood archive has no game dependencies.
client_dir := $(OUT)/client
client_lib := $(client_dir)/alpine_client
$(client_lib).a $(client_lib).h &: blood/client $(wildcard blood/client/*.blood) tools/blood.sh
	bash tools/blood.sh blood/client $(client_dir) alpine_client
$(client_dir)/client-test: tests/client.cpp $(client_lib).a $(client_lib).h
	$(compile) -pthread -I$(client_dir) $< $(client_lib).a -o $@

.PHONY: native-client native-client-build
native-client-build: $(client_lib).a $(client_lib).h
native-client: $(client_dir)/client-test
	$(client_dir)/client-test

# Host-owned read-only collision data and a native parity check.
queries_dir := $(OUT)/queries
queries_lib := $(queries_dir)/alpine_collision
$(queries_lib).a $(queries_lib).h &: blood/collision $(wildcard blood/collision/*.blood) tools/blood.sh
	bash tools/blood.sh blood/collision $(queries_dir) alpine_collision
$(queries_dir)/collision-host: tests/collision_host.cpp tests/footprint_cases.hpp include/alpine/collision.hpp include/alpine/space.hpp $(queries_lib).a $(queries_lib).h
	$(compile) -pthread -I$(queries_dir) $< $(queries_lib).a -o $@

.PHONY: queries queries-build queries-test
queries-build: $(queries_lib).a $(queries_lib).h
queries-test:
	bash tools/blood.sh tests/queries $(queries_dir) querygame test blood/collision
queries: $(queries_dir)/collision-host
	$(queries_dir)/collision-host

# Test calls that let each host choose its own trap policy.
$(queries_dir)/blood-call: tests/blood_call.cpp include/alpine/blood.hpp $(queries_lib).a $(queries_lib).h
	$(compile) -pthread -I$(queries_dir) $< $(queries_lib).a -o $@
.PHONY: blood-call
blood-call: $(queries_dir)/blood-call
	$(queries_dir)/blood-call
