footing_dir := $(OUT)/footing
footing := $(footing_dir)/footing
footing_src := examples/footing blood/atelier
$(footing): $(foreach pkg,$(footing_src),$(wildcard $(pkg)/*.blood) $(pkg)) tools/blood.sh
	bash tools/blood.sh examples/footing $(footing_dir) footing exe blood/atelier

.PHONY: footing-build footing-test footing
footing-build: $(footing)
footing-test:
	bash tools/blood.sh examples/footing $(footing_dir) footing test blood/atelier
footing: $(footing)
	$(footing) demo
