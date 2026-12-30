CXXFLAGS ?= -O2
compile = $(CXX) $(CPPFLAGS) $(CXXFLAGS) -std=c++17 -Wall -Wextra -UNDEBUG -Iinclude -Ibuild -Iexamples/orbit
rules = examples/orbit/rules
blood = bash tools/blood.sh $(rules) build orbit_rt
game = build/axis_rt.h build/axis_rt.a examples/orbit/game.hpp include/alpine/world.hpp build/orbit_rt.h build/orbit_rt.a

.PHONY: test core rules play display-test
test: core rules build/replay
	build/replay
core: build/world
	build/world
rules:
	bash tools/blood.sh blood/input build axis_rt test
	$(blood) test
play: build/orbit
	build/orbit
display-test: build/orbit
	bash tools/display-test.sh

build:
	mkdir -p $@
build/world: tests/world.cpp include/alpine/world.hpp include/alpine/history.hpp | build
	$(compile) $< -o $@
build/orbit_rt.h build/orbit_rt.a &: $(wildcard $(rules)/*.blood) $(rules) tools/blood.sh | build
	$(blood)
build/replay: tests/orbit.cpp include/alpine/history.hpp $(game)
	$(compile) $< build/orbit_rt.a build/axis_rt.a -o $@
build/orbit: examples/orbit/main.cpp include/alpine/x11.hpp $(game)
	$(compile) $< build/orbit_rt.a build/axis_rt.a -lX11 -o $@
build/axis_rt.h build/axis_rt.a &: $(wildcard blood/input/*.blood) blood/input tools/blood.sh | build
	bash tools/blood.sh blood/input build axis_rt
