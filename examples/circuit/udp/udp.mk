race := $(circuit_dir)/race
race_packages := examples/circuit/udp $(circuit_packages)
$(race): $(foreach pkg,$(race_packages),$(wildcard $(pkg)/*.blood) $(pkg)) tools/blood.sh
	bash tools/blood.sh examples/circuit/udp $(circuit_dir) race exe examples/circuit blood/replica

.PHONY: replication-live replication-live-build replication-live-test
replication-live-build: $(race)
replication-live: $(race)
	$(race)
replication-live-test:
	bash tools/blood.sh examples/circuit/udp $(circuit_dir) race test examples/circuit blood/replica
