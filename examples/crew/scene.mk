crew_dir := $(OUT)/crew
crew_policy := $(crew_dir)/crew.wasm

$(crew_policy): $(wildcard examples/crew/*.blood) examples/crew tools/blood.sh
	bash tools/blood.sh examples/crew $(crew_dir) crew wasm

.PHONY: crew crew-test crew-demo
crew: $(crew_policy)
crew-test: $(crew_policy)
	bash tools/blood.sh examples/crew $(crew_dir) crew test
	CREW_POLICY="$(abspath $(crew_policy))" python3 -B -m unittest discover -s tests -p 'test_crew_*.py' -v
crew-demo: $(crew_policy) seedlight-wasm
	python3 -B tests/crew-demo.py $(crew_policy) $(seedlight_dir)/seedlight.wasm

crew_native := $(crew_dir)/admit
$(crew_native): $(wildcard examples/crew/*.blood examples/crew/native/*.blood) examples/crew examples/crew/native tools/blood.sh
	bash tools/blood.sh examples/crew/native $(crew_dir) admit exe examples/crew

.PHONY: crew-native crew-native-test crew-native-demo
crew-native: $(crew_native)
crew-native-test: crew-fair-test
	CREW_NATIVE="$(abspath $(crew_native))" CREW_POLICY="$(abspath $(crew_policy))" python3 -B -m unittest discover -s tests -p 'test_crew_*.py' -v
crew-native-demo: $(crew_native) seedlight-wasm
	python3 -B tests/crew-demo.py --native $(crew_native) $(seedlight_dir)/seedlight.wasm

.PHONY: crew-fair-test
crew-fair-test: $(crew_native) $(crew_policy)
	node tests/crew-fair.mjs "$(abspath $(crew_native))" "$(abspath $(crew_policy))"

.PHONY: crew-mixed
crew-mixed: $(crew_native)
	python3 -B tests/crew-mixed.py "$(abspath $(crew_native))"

.PHONY: crew-depth crew-contention
crew-depth: $(crew_native) $(crew_policy)
	node tests/crew-depth.mjs "$(abspath $(crew_native))" "$(abspath $(crew_policy))"

crew-contention: $(crew_native) $(crew_policy) seedlight-wasm
	python3 -B tests/crew-contention.py --native "$(abspath $(crew_native))" --seedlight "$(abspath $(seedlight_dir)/seedlight.wasm)"
	python3 -B tests/crew-contention.py --wasm "$(abspath $(crew_policy))" --seedlight "$(abspath $(seedlight_dir)/seedlight.wasm)"

.PHONY: crew-session-test crew-startup
crew-session-test: $(crew_policy)
	CREW_TEST_WARM=1 CREW_NATIVE= CREW_POLICY="$(abspath $(crew_policy))" PYTHONPATH="$(abspath tests)" python3 -B -m unittest -v test_crew_session test_crew_late

crew-startup: $(crew_policy) seedlight-wasm
	python3 -B tests/crew-contention.py --wasm "$(abspath $(crew_policy))" --seedlight "$(abspath $(seedlight_dir)/seedlight.wasm)" --compare-startup

.PHONY: crew-memory
crew-memory: $(crew_policy) seedlight-wasm
	python3 -B tests/crew-memory.py "$(abspath $(crew_policy))" "$(abspath $(seedlight_dir)/seedlight.wasm)"
