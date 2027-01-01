BLOOD ?= $(if $(BLOOD_BIN),$(BLOOD_BIN),blood)
CC ?= clang
ROOT := $(abspath $(CURDIR)/../..)
OUT ?= $(ROOT)/target/live
CFLAGS := -O3 -std=c11 -fblocks -Wall -Wextra -Werror -I$(OUT) -I$(CURDIR)
FRAMEWORKS := -framework AudioToolbox -framework CoreAudio -framework CoreMIDI -framework CoreFoundation
SRCS := $(CURDIR)/blood_piano.c $(CURDIR)/cli.c $(CURDIR)/dsp_worker.c $(CURDIR)/host_common.c $(CURDIR)/selftest.c $(CURDIR)/bench.c

.PHONY: all clean blood-lib
all: $(OUT)/blood-piano

# Always delegate to `blood build` (incremental) so changes in pkg/sounds,
# workspace.blood, and live/*.blood are tracked without stale staticlibs.
blood-lib:
	@mkdir -p $(OUT)
	cd $(ROOT) && $(BLOOD) build sounds.live --release --opt 3 --emit staticlib \
		--emit-header $(OUT)/bs_piano.h --rt-prefix bs_rt -o $(OUT)/libbs_piano.a

$(OUT)/blood-piano: $(SRCS) $(CURDIR)/ring.h $(CURDIR)/dsp_host.h $(CURDIR)/host_common.h blood-lib
	$(CC) $(CFLAGS) $(SRCS) $(OUT)/libbs_piano.a $(FRAMEWORKS) -lm -lpthread -o $@

clean:
	rm -rf $(OUT)
