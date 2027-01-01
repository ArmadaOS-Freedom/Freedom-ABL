# Run from src/ with the pinned OpenABL dependencies.
ENTRY_DIR := $(abspath $(dir $(lastword $(MAKEFILE_LIST))))
include Makefile
EFI_F += -I$(ENTRY_DIR)
VPATH := $(ENTRY_DIR):$(VPATH)
SESSION = $(COMMON) $(BUILD)/entry.obj $(BUILD)/gbl_control.obj \
    $(BUILD)/bridge.obj $(BUILD)/android_state.obj $(BUILD)/android_efi.obj

# This target has no vendor port. An unavailable platform must yield.
$(BUILD)/ENTRY.EFI: $(SESSION) $(BUILD)/unsupported.obj
	$(LINKEFI) /out:$@ $^
