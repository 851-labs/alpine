facecheck_dir := $(OUT)/facecheck
facecheck := $(facecheck_dir)/facecheck
facecheck_src := examples/facecheck blood/atelier
$(facecheck): $(foreach pkg,$(facecheck_src),$(wildcard $(pkg)/*.blood) $(pkg)) tools/blood.sh
	bash tools/blood.sh examples/facecheck $(facecheck_dir) facecheck exe blood/atelier

.PHONY: facecheck-build facecheck-test facecheck
facecheck-build: $(facecheck)
facecheck-test:
	bash tools/blood.sh examples/facecheck $(facecheck_dir) facecheck test blood/atelier
facecheck: $(facecheck)
	$(facecheck) check examples/facecheck/turn.json
	@status=0; $(facecheck) check - < examples/facecheck/drift.json || status=$$?; test "$$status" = 1
	@status=0; printf '{' | $(facecheck) check - || status=$$?; test "$$status" = 2
	@status=0; $(facecheck) pair examples/facecheck/pair.json || status=$$?; test "$$status" = 1
	$(facecheck) blink - < examples/facecheck/blink.json
	$(facecheck) iris examples/facecheck/iris.json
	@status=0; $(facecheck) iris - < examples/facecheck/slide.json || status=$$?; test "$$status" = 1
