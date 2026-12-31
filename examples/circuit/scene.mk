circuit_dir := $(OUT)/replication
circuit := $(circuit_dir)/circuit
circuit_packages := examples/circuit blood/replica
$(circuit): $(foreach pkg,$(circuit_packages),$(wildcard $(pkg)/*.blood) $(pkg)) tools/blood.sh
	bash tools/blood.sh examples/circuit $(circuit_dir) circuit exe blood/replica

.PHONY: replication replication-build replication-test
replication-build: $(circuit)
replication-test:
	bash tools/blood.sh examples/circuit $(circuit_dir) circuit test blood/replica
replication: $(circuit)
	$(circuit)

.PHONY: replica-test
replica-test:
	bash tools/blood.sh blood/replica $(circuit_dir) replica test

.PHONY: replication-budget
replication-budget: $(circuit)
	$(circuit) budget

include examples/circuit/udp/udp.mk

input_demo := $(circuit_dir)/inputs
input_packages := examples/circuit/inputs blood/replica
$(input_demo): $(foreach pkg,$(input_packages),$(wildcard $(pkg)/*.blood) $(pkg)) tools/blood.sh
	bash tools/blood.sh examples/circuit/inputs $(circuit_dir) inputs exe blood/replica

.PHONY: replication-inputs
replication-inputs: $(input_demo)
	$(input_demo)

playout_demo := $(circuit_dir)/playout
playout_packages := examples/circuit/playout examples/circuit blood/replica
$(playout_demo): $(foreach pkg,$(playout_packages),$(wildcard $(pkg)/*.blood) $(pkg)) tools/blood.sh
	bash tools/blood.sh examples/circuit/playout $(circuit_dir) playout exe examples/circuit blood/replica

.PHONY: replication-playout
replication-playout: $(playout_demo)
	$(playout_demo)

include examples/circuit/radio/radio.mk
