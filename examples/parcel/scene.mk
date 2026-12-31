parcel_dir := $(OUT)/parcel
parcel_lib := $(parcel_dir)/parcel_rt
$(parcel_lib).a $(parcel_lib).h &: examples/parcel $(wildcard examples/parcel/*.blood) tools/blood.sh
	bash tools/blood.sh examples/parcel $(parcel_dir) parcel_rt

.PHONY: parcel-build parcel-test
parcel-build: $(parcel_lib).a $(parcel_lib).h
parcel-test:
	bash tools/blood.sh examples/parcel $(parcel_dir) parcel_rt test

$(parcel_dir)/host: tests/parcel.cpp include/alpine/blood.hpp $(parcel_lib).a $(parcel_lib).h
	$(compile) -I$(parcel_dir) $< $(parcel_lib).a -o $@

.PHONY: parcel
parcel: $(parcel_dir)/host
	$(parcel_dir)/host
