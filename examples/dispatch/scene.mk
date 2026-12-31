dispatch_dir := $(OUT)/dispatch
dispatch_lib := $(dispatch_dir)/dispatch_rt
$(dispatch_lib).a $(dispatch_lib).h &: examples/dispatch $(wildcard examples/dispatch/*.blood) tools/blood.sh
	bash tools/blood.sh examples/dispatch $(dispatch_dir) dispatch_rt

.PHONY: dispatch-build dispatch-test dispatch
dispatch-build: $(dispatch_lib).a $(dispatch_lib).h
dispatch-test:
	bash tools/blood.sh examples/dispatch $(dispatch_dir) dispatch_rt test
$(dispatch_dir)/authority: examples/dispatch/authority.cpp include/alpine/blood.hpp $(dispatch_lib).a $(dispatch_lib).h
	$(compile) -I$(dispatch_dir) $< $(dispatch_lib).a -o $@
dispatch: $(dispatch_dir)/authority
	$(dispatch_dir)/authority

# Compile the exact forbidden call with the same headers as the working host.
.PHONY: dispatch-binding-test
dispatch-binding-test: $(dispatch_dir)/authority
	@set -eu; log="$(dispatch_dir)/wrong-binding.log"; \
	if $(compile) -I$(dispatch_dir) -fexceptions -DDISPATCH_WRONG_BINDING \
		-fsyntax-only examples/dispatch/authority.cpp >"$$log" 2>&1; then \
		echo "Throwing wrapper accepted as raw export" >&2; exit 1; \
	fi; \
	grep -q 'try_blood' "$$log" || { cat "$$log"; exit 1; }; \
	echo "PASS rejected throwing wrapper at compile time"
