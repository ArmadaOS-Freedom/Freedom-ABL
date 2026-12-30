# Run from the prototype source root with the pinned OpenABL dependencies.
ENTRY_DIR := $(abspath $(dir $(lastword $(MAKEFILE_LIST))))
include Makefile
EFI_F += -I$(ENTRY_DIR)
VPATH := $(ENTRY_DIR):$(VPATH)
SESSION = $(COMMON) $(BUILD)/entry.obj $(BUILD)/gbl_control.obj \
    $(BUILD)/bridge.obj $(BUILD)/android_state.obj $(BUILD)/android_efi.obj

# This target has no vendor port. An unavailable platform must yield.
$(BUILD)/ENTRY.EFI: $(SESSION) $(BUILD)/unsupported.obj
	$(LINKEFI) /out:$@ $^

# Only lab targets refer to the artificial provider and test continuation.
$(BUILD)/LABENTRY.EFI: $(SESSION) $(BUILD)/lab_platform.obj
	$(LINKEFI) /out:$@ $^
$(BUILD)/OBSERVE.EFI: $(COMMON) $(BUILD)/observer.obj
	$(LINKEFI) /out:$@ $^
$(BUILD)/PARENT.EFI: $(COMMON) $(BUILD)/return_parent.obj
	$(LINKEFI) /out:$@ $^
