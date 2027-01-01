# Builds "Blood Piano.app" with clang and swiftc. No Xcode project.
#   make -C live/macos/app            build, sign ad hoc, and verify the signature
#   make -C live/macos/app selftest   also run the silent self-test
BLOOD ?= $(if $(BLOOD_BIN),$(BLOOD_BIN),blood)
MACOS := $(abspath $(CURDIR)/..)
ROOT := $(abspath $(CURDIR)/../../..)
OUT ?= $(ROOT)/target/live
override OUT := $(abspath $(OUT))
WORK := $(OUT)/app
APP := $(OUT)/Blood Piano.app
TARGET ?= arm64-apple-macos15.0
SDK := $(shell xcrun --show-sdk-path)
BUILD := $(shell date +%Y%m%d.%H%M%S)
SIGN ?= -

SWIFT := $(addprefix $(CURDIR)/,Theme.swift Spec.swift Piano.swift Controls.swift Keys.swift Deck.swift App.swift SelfTest.swift Regressions.swift main.swift)
CFLAGS := -O3 -std=c11 -fblocks -Wall -Wextra -Werror -target $(TARGET) -isysroot "$(SDK)" -I"$(OUT)" -I"$(MACOS)" -I"$(CURDIR)"
FRAMEWORKS := -framework AppKit -framework AudioToolbox -framework CoreAudio -framework CoreMIDI
HEADERS := $(MACOS)/ring.h $(MACOS)/dsp_host.h $(MACOS)/host_common.h $(OUT)/bs_piano.h

.PHONY: all bundle selftest clean blood-lib
all: bundle

blood-lib:
	$(MAKE) -C "$(MACOS)" blood-lib BLOOD="$(BLOOD)" OUT="$(OUT)"

# Written by blood-lib. The no-op recipe makes make look at its new timestamp.
$(OUT)/bs_piano.h: blood-lib
	@:

$(WORK)/dsp_worker.o: $(MACOS)/dsp_worker.c $(HEADERS)
	@mkdir -p "$(WORK)"
	clang $(CFLAGS) -c "$<" -o "$@"

$(WORK)/host_common.o: $(MACOS)/host_common.c $(HEADERS)
	@mkdir -p "$(WORK)"
	clang $(CFLAGS) -c "$<" -o "$@"

$(WORK)/bridge.o: $(CURDIR)/bridge.c $(CURDIR)/bridge.h $(HEADERS)
	@mkdir -p "$(WORK)"
	clang $(CFLAGS) -c "$<" -o "$@"

$(WORK)/BloodPiano: $(SWIFT) $(WORK)/bridge.o $(WORK)/dsp_worker.o $(WORK)/host_common.o blood-lib
	swiftc -O -whole-module-optimization -swift-version 5 -warnings-as-errors -target $(TARGET) -sdk "$(SDK)" \
		-module-name BloodPiano -import-objc-header "$(CURDIR)/bridge.h" -Xcc -I"$(OUT)" -Xcc -I"$(MACOS)" \
		$(SWIFT) "$(WORK)/bridge.o" "$(WORK)/dsp_worker.o" "$(WORK)/host_common.o" "$(OUT)/libbs_piano.a" $(FRAMEWORKS) -Xlinker -dead_strip -o "$@"
	strip -x "$@"

$(WORK)/AppIcon.icns: $(CURDIR)/icon/make_icon.swift
	@mkdir -p "$(WORK)"
	swiftc -O -target $(TARGET) -sdk "$(SDK)" "$<" -o "$(WORK)/make_icon"
	"$(WORK)/make_icon" "$(WORK)/AppIcon.iconset"
	iconutil -c icns "$(WORK)/AppIcon.iconset" -o "$@"

bundle: $(WORK)/BloodPiano $(WORK)/AppIcon.icns $(CURDIR)/Info.plist $(ROOT)/LICENSE $(ROOT)/THIRD-PARTY-NOTICES.md
	rm -rf "$(APP)"
	mkdir -p "$(APP)/Contents/MacOS" "$(APP)/Contents/Resources"
	sed 's/@BUILD@/$(BUILD)/' "$(CURDIR)/Info.plist" > "$(APP)/Contents/Info.plist"
	plutil -lint -s "$(APP)/Contents/Info.plist"
	cp "$(WORK)/BloodPiano" "$(APP)/Contents/MacOS/BloodPiano"
	cp "$(WORK)/AppIcon.icns" "$(APP)/Contents/Resources/AppIcon.icns"
	cp "$(ROOT)/LICENSE" "$(APP)/Contents/Resources/LICENSE"
	cp "$(ROOT)/THIRD-PARTY-NOTICES.md" "$(APP)/Contents/Resources/THIRD-PARTY-NOTICES.md"
	codesign --force --sign "$(SIGN)" "$(APP)"
	codesign --verify --deep --strict --verbose=2 "$(APP)"

selftest: bundle
	BLOOD_SOUND_SILENT=1 "$(APP)/Contents/MacOS/BloodPiano" --selftest

clean:
	rm -rf "$(WORK)" "$(APP)"
