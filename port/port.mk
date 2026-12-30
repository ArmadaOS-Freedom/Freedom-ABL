PORT := $(abspath $(dir $(lastword $(MAKEFILE_LIST))))
PARENT_DIR ?= $(PORT)/..
include $(PARENT_DIR)/entry.mk

# Explicit board target, built only with a supplied, pinned profile. The
# generic entry and the old path-backed lab keep their original contract.
$(BUILD)/buffer_entry.obj: $(BUILD)/tb_profile.h
$(BUILD)/TB323FU.EFI: $(COMMON) $(BUILD)/buffer_entry.obj $(BUILD)/console.obj $(BUILD)/bridge.obj \
                      $(BUILD)/android_state.obj $(BUILD)/android_efi.obj
	$(LINKEFI) /out:$@ $^

$(BUILD)/owner_other.obj: $(PORT)/owner.c $(BUILD)/bindings.h
	clang $(EFI_F) -DFOREIGN_OWNER -MMD -MP -c $< -o $@
$(BUILD)/FOREIGN.EFI: $(COMMON) $(BUILD)/owner_other.obj
	$(LINKEFI) /out:$@ $^
EFI_F += -I$(PORT)
VPATH := $(PORT):$(VPATH)
$(BUILD)/BUFFEROWNER.EFI: $(COMMON) $(BUILD)/owner.obj
	$(LINKEFI) /out:$@ $^
