#             __________               __   ___.
#   Open      \______   \ ____   ____ |  | _\_ |__   _______  ___
#   Source     |       _//  _ \_/ ___\|  |/ /| __ \ /  _ \  \/  /
#   Jukebox    |    |   (  <_> )  \___|    < | \_\ (  <_> > <  <
#   Firmware   |____|_  /\____/ \___  >__|_ \|___  /\____/__/\_ \
#                     \/            \/     \/    \/            \/
#
# ipodvpd: an iPod's description (SysInfoExtended) by SCSI INQUIRY only.
# "make" builds it (macOS); "make test" runs its host test, which also
# checks the classic's description as firmware/usbstack/usb_storage.c gives
# it, and compare_template.py.

CC ?= cc
CFLAGS += -std=gnu11 -Wall -W -O2
ROOT = ../..

ifeq ($(shell uname),Darwin)
LDLIBS = -framework CoreFoundation -framework IOKit
endif

ipodvpd: ipodvpd.c vpd.c vpd.h
	$(CC) $(CFLAGS) -o $@ ipodvpd.c vpd.c $(LDLIBS)

test-build/identity_part.c: $(ROOT)/firmware/usbstack/usb_storage.c \
		extract_identity.py
	@mkdir -p test-build
	python3 extract_identity.py $< $@

test-build/test_vpd: test_vpd.c vpd.c vpd.h test-build/identity_part.c \
		$(ROOT)/firmware/usbstack/ipod_sysinfo_6g.h
	$(CC) $(CFLAGS) -Wno-unused-function -Itest-build \
		-I$(ROOT)/firmware/usbstack -I$(ROOT)/firmware/target/arm/s5l8702 \
		-Itest-include -o $@ test_vpd.c vpd.c

test: test-build/test_vpd
	./test-build/test_vpd
	./test_compare_template.sh $(ROOT)/firmware/usbstack/ipod_sysinfo_5g.h

clean:
	rm -rf ipodvpd test-build

.PHONY: test clean
