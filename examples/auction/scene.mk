auction_dir := $(OUT)/multiplayer
auction := $(auction_dir)/auction
auction_packages := examples/auction blood/net blood/sim
$(auction): $(foreach pkg,$(auction_packages),$(wildcard $(pkg)/*.blood) $(pkg)) tools/blood.sh
	bash tools/blood.sh examples/auction $(auction_dir) auction exe blood/net blood/sim

.PHONY: auction auction-test
auction: $(auction) auction-test
auction-test:
	bash tools/blood.sh examples/auction $(auction_dir) auction test blood/net blood/sim
