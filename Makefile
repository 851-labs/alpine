OUT ?= build
CXXFLAGS ?= -O2
compile = $(CXX) $(CPPFLAGS) $(CXXFLAGS) -std=c++17 -Wall -Wextra -UNDEBUG -Iinclude -I$(OUT) -Iexamples/orbit
rules = examples/orbit/rules
blood = bash tools/blood.sh $(rules) $(OUT) orbit_rt
game = $(OUT)/axis_rt.h $(OUT)/axis_rt.a examples/orbit/game.hpp include/alpine/world.hpp $(OUT)/orbit_rt.h $(OUT)/orbit_rt.a

.PHONY: test core rules play display-test
test: core rules $(OUT)/replay
	$(OUT)/replay
core: $(OUT)/world
	$(OUT)/world
rules:
	bash tools/blood.sh blood/input $(OUT) axis_rt test
	$(blood) test
play: $(OUT)/orbit
	$(OUT)/orbit
display-test: $(OUT)/orbit
	OUT="$(OUT)" bash tools/display-test.sh

$(OUT):
	mkdir -p $@
$(OUT)/world: tests/world.cpp include/alpine/world.hpp include/alpine/history.hpp | $(OUT)
	$(compile) $< -o $@
$(OUT)/orbit_rt.h $(OUT)/orbit_rt.a &: $(wildcard $(rules)/*.blood) $(rules) tools/blood.sh | $(OUT)
	$(blood)
$(OUT)/replay: tests/orbit.cpp include/alpine/history.hpp $(game)
	$(compile) $< $(OUT)/orbit_rt.a $(OUT)/axis_rt.a -o $@
$(OUT)/orbit: examples/orbit/main.cpp include/alpine/x11.hpp $(game)
	$(compile) $< $(OUT)/orbit_rt.a $(OUT)/axis_rt.a -lX11 -o $@
$(OUT)/axis_rt.h $(OUT)/axis_rt.a &: $(wildcard blood/input/*.blood) blood/input tools/blood.sh | $(OUT)
	bash tools/blood.sh blood/input $(OUT) axis_rt
