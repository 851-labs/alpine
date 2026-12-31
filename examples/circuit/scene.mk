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
