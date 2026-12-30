OABL ?= /oabl
DEPS ?= /deps
BUILD ?= /tmp/build
EDK ?= $(OABL)/build/edk2
EFI_F := -target aarch64-unknown-windows -ffreestanding -fno-stack-protector -fshort-wchar \
    -fno-math-errno -O2 -fdata-sections -ffunction-sections -std=gnu11 -DOABL_UEFI \
    -I. -I$(BUILD) -I$(DEPS) -I$(OABL) -I$(OABL)/Rt/Include \
    -isystem $(EDK)/MdePkg/Include -isystem $(EDK)/MdePkg/Include/AArch64 \
    -isystem $(EDK)/MdeModulePkg/Include -isystem $(EDK)/EmbeddedPkg/Include \
    -isystem $(EDK)/QcomModulePkg/Include -Wall -Wextra -Werror -Wno-unused-parameter
OABL_UNITS = Base/Buffer Base/Text Base/Print Rt/Rt Efi/Efi Core/EfiData Core/Sha2 Core/Bls Core/BootEntry
FDT_DIR = $(EDK)/EmbeddedPkg/Library/FdtLib
FDT_OBJS = $(addprefix $(BUILD)/,$(addsuffix .obj,fdt fdt_ro fdt_rw fdt_wip))
COMMON = $(addprefix $(BUILD)/,$(addsuffix .obj,$(notdir $(OABL_UNITS)))) \
    $(BUILD)/monocypher.obj $(BUILD)/monocypher-ed25519.obj $(BUILD)/policy.obj $(BUILD)/common.obj
VPATH = efi:tests:$(OABL)/Base:$(OABL)/Rt:$(OABL)/Core:$(OABL)/Efi:$(DEPS):$(FDT_DIR)
LINKEFI = lld-link /entry:efi_main /nodefaultlib /machine:arm64 /opt:ref /timestamp:0 /subsystem:efi_application

ifneq ($(filter 1 commit checkpoint,$(LAB)),)
EFI_F += -DFABL_LAB_CHILD
LAB_CHILD = $(BUILD)/start_child.obj
else ifneq ($(filter guest checkpoint-guest checkpoint-guest-bli,$(LAB)),)
EFI_F += -DFABL_LAB_GUEST
LAB_CHILD = $(BUILD)/start_guest.obj
endif
ifneq ($(filter commit checkpoint checkpoint-guest checkpoint-guest-bli,$(LAB)),)
EFI_F += -DFABL_LAB_COMMIT
endif
ifneq ($(filter checkpoint checkpoint-guest checkpoint-guest-bli,$(LAB)),)
EFI_F += -DFABL_LAB_CHECKPOINT
endif
ifeq ($(LAB),checkpoint-guest-bli)
EFI_F += -DFABL_LAB_BLI
endif

all: $(BUILD)/BOOTAA64.EFI $(BUILD)/FABL.EFI
$(FDT_OBJS) $(BUILD)/selection.obj: EFI_F += -include efi/fdt_environment.h
$(FDT_OBJS): EFI_F += -Wno-sign-compare
$(BUILD)/%.obj: %.c $(BUILD)/bindings.h
	clang $(EFI_F) -MMD -MP -c $< -o $@
$(BUILD)/BOOTAA64.EFI: $(COMMON) $(BUILD)/runner.obj $(BUILD)/bridge.obj
	$(LINKEFI) /out:$@ $^
$(BUILD)/STATE.EFI: $(COMMON) $(BUILD)/state_runner.obj $(BUILD)/bridge.obj $(BUILD)/android_state.obj $(BUILD)/android_efi.obj
	$(LINKEFI) /out:$@ $^
$(BUILD)/CONTROL.EFI: $(COMMON) $(BUILD)/control_runner.obj $(BUILD)/gbl_control.obj $(BUILD)/bridge.obj $(BUILD)/android_state.obj $(BUILD)/android_efi.obj
	$(LINKEFI) /out:$@ $^
$(BUILD)/TESTCHILD.EFI: $(COMMON) $(BUILD)/child.obj
	$(LINKEFI) /out:$@ $^
$(BUILD)/FABL.EFI: $(COMMON) $(BUILD)/fabl.obj $(BUILD)/linux.obj $(BUILD)/handoff.obj \
    $(BUILD)/selection.obj $(BUILD)/DeviceTree.obj $(FDT_OBJS) $(LAB_CHILD)
	$(LINKEFI) /out:$@ $^
-include $(wildcard $(BUILD)/*.d)

.PHONY: all test
test:
	gcc -I. -g -fsanitize=address,undefined -Wall -Wextra -Werror tests/policy.c efi/policy.c -o /tmp/test-policy
	/tmp/test-policy
	gcc -I. -g -fsanitize=address,undefined -Wall -Wextra -Werror tests/android_state.cases.c efi/android_state.c -o /tmp/test-state
	/tmp/test-state
	python3 -m unittest discover -s tests -v
