radio_demo := $(circuit_dir)/radio
radio_packages := examples/circuit/radio blood/replica
$(radio_demo): $(foreach pkg,$(radio_packages),$(wildcard $(pkg)/*.blood) $(pkg)) tools/blood.sh
	bash tools/blood.sh examples/circuit/radio $(circuit_dir) radio exe blood/replica

.PHONY: replication-radio
replication-radio: $(radio_demo)
	$(radio_demo)
