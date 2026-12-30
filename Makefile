CXXFLAGS ?= -O2
compile = $(CXX) $(CPPFLAGS) $(CXXFLAGS) -std=c++17 -Wall -Wextra -UNDEBUG -Iinclude -Ibuild -Iexamples/orbit
rules = examples/orbit/rules
blood = bash tools/blood.sh $(rules) build orbit_rt
game = examples/orbit/game.hpp include/alpine/world.hpp build/rules.h build/rules.a

.PHONY: test core rules play display-test
test: core rules build/replay
	build/replay
core: build/world
	build/world
rules:
	$(blood) test
play: build/orbit
	build/orbit
display-test: build/orbit
	bash tools/display-test.sh

build:
	mkdir -p $@
build/world: tests/world.cpp include/alpine/world.hpp | build
	$(compile) $< -o $@
build/rules.h build/rules.a &: $(wildcard $(rules)/*.blood) $(rules) tools/blood.sh | build
	$(blood)
build/replay: tests/orbit.cpp $(game)
	$(compile) $< build/rules.a -o $@
build/orbit: examples/orbit/main.cpp include/alpine/x11.hpp $(game)
	$(compile) $< build/rules.a -lX11 -o $@
