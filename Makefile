CC      := clang
CFLAGS  := -arch arm64 -O2 -Wall -Wextra -Werror
BUILD   := build
BUNDLE  := $(BUILD)/rastertobrother145-fast.bundle
FILTER  := $(BUNDLE)/Contents/MacOS/rastertobrother145-fast
PPD_OUT := $(BUILD)/Brother_MFC-295CN_Fast.ppd
PPD_GZ  := $(BUILD)/Brother_MFC-295CN_Fast_CUPS.gz
BENCH   := $(BUILD)/brother-usb-bench
PKG     := $(BUILD)/Brother_MFC-295CN_Fast_Driver.pkg

ORIG_FILTER ?= /Library/Printers/Brother/Filter/rastertobrother145.bundle/Contents/MacOS/rastertobrother145
ORIG_PPD    ?= /Library/Printers/PPDs/Contents/Resources/Brother MFC-295CN CUPS.gz

.PHONY: all pkg test clean

all: $(FILTER) $(BUNDLE)/Contents/Info.plist $(BENCH) $(PPD_OUT) $(PPD_GZ)

$(FILTER): src/rastertobrother145_fast.c
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -o $@ $<
	codesign --force --sign - $@

$(BUNDLE)/Contents/Info.plist: bundle/Info.plist
	@mkdir -p $(dir $@)
	cp $< $@

$(BENCH): src/brother_usb_bench.c
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -framework IOKit -framework CoreFoundation -o $@ $<
	codesign --force --sign - $@

$(PPD_OUT) $(PPD_GZ): scripts/patch_ppd.py
	@mkdir -p $(BUILD)
	python3 scripts/patch_ppd.py "$(ORIG_PPD)" $(PPD_OUT) $(PPD_GZ)

pkg: all
	@rm -rf $(BUILD)/pkgroot
	@mkdir -p "$(BUILD)/pkgroot/Library/Printers/Brother/Filter"
	@mkdir -p "$(BUILD)/pkgroot/Library/Printers/PPDs/Contents/Resources"
	cp -R "$(BUNDLE)" "$(BUILD)/pkgroot/Library/Printers/Brother/Filter/"
	cp "$(PPD_GZ)" "$(BUILD)/pkgroot/Library/Printers/PPDs/Contents/Resources/Brother MFC-295CN Fast CUPS.gz"
	pkgbuild \
		--root $(BUILD)/pkgroot \
		--identifier com.local.brother.mfc295cn.fast \
		--version 1.0.0 \
		--ownership recommended \
		$(PKG)

test: all
	@echo "=== Checking native arm64 Mach-O binaries ==="
	file "$(FILTER)" "$(BENCH)"
	@file "$(FILTER)" | grep -q "arm64"
	@file "$(BENCH)" | grep -q "arm64"
	@echo "=== Validating generated PPD with cupstestppd ==="
	cupstestppd $(PPD_OUT)
	@grep -q '^\*DefaultOutputOrder: Normal' $(PPD_OUT)
	@echo "=== Generating 3-page test raster via cupsfilter ==="
	@printf "Page 1: Brother MFC-295CN Fast Driver Test\fPage 2: Second Page Transfer Test\fPage 3: Third Page Transfer Test\n" > $(BUILD)/test3.txt
	/usr/sbin/cupsfilter -p $(PPD_OUT) -m application/vnd.cups-raster -o PageSize=A4 $(BUILD)/test3.txt > $(BUILD)/test3.ras 2> $(BUILD)/cupsfilter.log
	@echo "=== Running rastertobrother145-fast with DEVICE_URI=usb://... ==="
	@python3 -c '\
import os, subprocess, time; \
env = os.environ.copy(); \
env["PPD"] = "$(PPD_OUT)"; \
env["DEVICE_URI"] = "usb://Brother/MFC-295CN?serial=TEST"; \
env["SOFTWARE"] = "CUPS/2.3.4"; \
env["BROTHER_ORIG_FILTER"] = "$(ORIG_FILTER)"; \
t0 = time.time(); \
p = subprocess.run(["$(FILTER)", "1", "test", "test3.txt", "1", "PageSize=A4", "$(BUILD)/test3.ras"], env=env, capture_output=True); \
dt = time.time() - t0; \
open("$(BUILD)/test3.prn", "wb").write(p.stdout); \
print(f"Exit code: {p.returncode}, Time: {dt:.3f}s, Output bytes: {len(p.stdout)}"); \
print(p.stderr.decode("latin1", errors="replace").strip()); \
assert p.returncode == 0, f"Filter failed with {p.returncode}"; \
assert dt < 3.0, f"Filter too slow: {dt:.3f}s"; \
assert b"\x1b|\x01\x00\x0b\x1b@" in p.stdout, "Missing Brother HBP header"; \
assert b"@PJL" not in p.stdout, "Unexpected @PJL command found in output"; \
assert b"USTATUS" not in p.stdout, "Unexpected USTATUS command found in output"; \
print("ALL CHECKS PASSED"); \
'

clean:
	rm -rf $(BUILD)
