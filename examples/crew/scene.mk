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
