#             __________               __   ___.
#   Open      \______   \ ____   ____ |  | _\_ |__   _______  ___
#   Source     |       _//  _ \_/ ___\|  |/ /| __ \ /  _ \  \/  /
#   Jukebox    |    |   (  <_> )  \___|    < | \_\ (  <_> > <  <
#   Firmware   |____|_  /\____/ \___  >__|_ \|___  /\____/__/\_ \
#                     \/            \/     \/    \/            \/
#

INCLUDES += -I$(APPSDIR)
SRC += $(call preprocess, $(APPSDIR)/SOURCES)

CONFIGFILE := $(FIRMDIR)/export/config/$(MODELNAME).h
BOOTLDS := $(FIRMDIR)/target/$(CPU)/$(MANUFACTURER)/boot.lds
BOOTLINK := $(BUILDDIR)/boot.link

CLEANOBJS += $(BUILDDIR)/bootloader.*

# FIXME: PP arm targets need this, otherwise we can't find __div0
EXTRA_SPECIAL_LIBS = $(call a2lnk, $(CORE_LIBS))

.SECONDEXPANSION:

$(BOOTLINK): $(BOOTLDS) $(CONFIGFILE)
	$(call PRINTS,PP $(@F))
	$(call preprocess2file,$<,$@,)

$(BUILDDIR)/bootloader.elf: $$(OBJ) $(FIRMLIB) $(CORE_LIBS) $$(BOOTLINK)
	$(call PRINTS,LD $(@F))$(CC) $(GCCOPTS) -Os -nostdlib -o $@ $(OBJ) \
		-L$(BUILDDIR)/firmware -lfirmware \
		-L$(BUILDDIR)/lib $(call a2lnk, $(CORE_LIBS)) $(EXTRA_SPECIAL_LIBS) \
		-lgcc -T$(BOOTLINK) $(GLOBAL_LDOPTS) \
		-Wl,--gc-sections -Wl,-Map,$(BUILDDIR)/bootloader.map

$(BUILDDIR)/bootloader.bin : $(BUILDDIR)/bootloader.elf
	$(call PRINTS,OC $(@F))$(call objcopy,$<,$@)

$(BUILDDIR)/$(BINARY) : $(BUILDDIR)/bootloader.bin $(MKFIRMWARE_TOOL)
	$(call PRINTS,Build bootloader file)$(MKFIRMWARE) $< $@

ifeq ($(MODELNAME),ipod6g)
# The quiet start's picture (ipod-s5l87xx.c), packed: the firmware's boot
# logo as a palette and PackBits groups, about a quarter of its size
$(BMPINCDIR)/bootlogo_packed.h: $(ROOTDIR)/apps/bitmaps/native/bootlogo.64x80x16.bmp $(TOOLSDIR)/bmp2rb
	$(SILENT)mkdir -p $(dir $@)
	$(call PRINTS,BMP2RB -p $(<F))$(BMP2RB_NATIVE) -p -i bootlogo_packed $< > $@.tmp && mv $@.tmp $@
endif
