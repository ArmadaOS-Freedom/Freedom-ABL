# Build the pre-migration pair with the same board gate and v0.1 renderer.
include /port/port.mk
VPATH := /device:$(VPATH)
THEME := /tmp/star-menu
OBJDIR := $(wildcard $(THEME)/build/obj/[0-9]*)
ifneq ($(words $(OBJDIR)),1)
$(error expected exactly one clean v0.1 tree)
endif
UIFLAGS := -I$(THEME) -I$(THEME)/build/microui/src -isystem $(THEME)/build/edk2/QcomModulePkg/Include \
    -Iefi -I/prior/Abl/QcomModulePkg/Library/BootLib -DMDEPKG_NDEBUG \
    -DMENU_VERSION=\"$(shell cat /star/VERSION)\" $(EFI_F)
UI := $(wildcard $(OBJDIR)/Ui/*.o) $(wildcard $(OBJDIR)/Ui/Lang/*.o) $(wildcard $(OBJDIR)/View/*.o) \
    $(BUILD)/session.obj $(OBJDIR)/Efi/Input.o $(addprefix $(BUILD)/board-,Qcom.obj Display.obj SysInfo.obj) \
    $(addprefix $(OBJDIR)/Core/,SysInfoText.o Soc.o) \
    $(OBJDIR)/Gfx/Raster.o $(OBJDIR)/Gfx/Draw.o $(OBJDIR)/assets.o \
    $(THEME)/build/obj/microui/microui.o
$(BUILD)/board-%.obj: $(BUILD)/read-%.c
	clang $(UIFLAGS) -Wno-unused-variable -c $< -o $@
$(BUILD)/session.obj: $(THEME)/Core/Settings.c
	clang $(UIFLAGS) -UOABL_UEFI -c $< -o $@
$(BUILD)/hardware_menu.obj: private UIFLAGS += -DFABL_NATIVE_DISK
$(BUILD)/hardware_menu.obj: /device/hardware_menu.c
	clang $(UIFLAGS) -c $< -o $@
$(BUILD)/cache-%.obj: /entry/menu/%.c
	clang $(UIFLAGS) -c $< -o $@
$(BUILD)/menu_usb.obj: $(BUILD)/control_profile.h $(BUILD)/bindings.h /device/boot_options.h /device/boot_catalog.h
$(BUILD)/menu_usb.obj: /device/arm64_inputs.h
$(BUILD)/freedom12.obj: private EFI_F += -include efi/fdt_environment.h -I/device
$(BUILD)/freedom12.obj: $(BUILD)/freedom_profile.h /device/native_disk.h /device/signed_read.h /device/deferred_efi.h
$(BUILD)/freedom12.obj $(BUILD)/menu_usb.obj: private EFI_F += -DFABL_NATIVE_DISK
$(BUILD)/common.obj: private EFI_F += -Iefi
$(BUILD)/menu_usb.obj: private EFI_F += -I/device
$(BUILD)/freedom12.obj: private EFI_F += -Dtrace=linux_trace
ifeq ($(FABL_NATIVE_MODE),boot)
$(BUILD)/freedom12.obj $(BUILD)/menu_usb.obj: private EFI_F += -DFABL_NATIVE_BOOT
$(BUILD)/freedom12.obj: /device/native_boot.h
NATIVE_ENTRY := $(BUILD)/native_entry.obj
$(NATIVE_ENTRY): /device/native_entry.S /device/native_entry.sh
	bash /device/native_entry.sh "$@"
endif
$(BUILD)/native-window.lib: /device/native_disk.c /device/native_disk.h /device/native_window.sh /device/native_window.c /device/native_libc.h
	bash /device/native_window.sh "$@"
$(BUILD)/DEVICE-MENU.EFI: $(COMMON) $(BUILD)/hardware_menu.obj $(addprefix $(BUILD)/cache-,icons.obj shapes.obj faces.obj) $(UI) \
    $(BUILD)/freedom12.obj $(BUILD)/menu_usb.obj $(BUILD)/menu_control.obj $(FDT_OBJS) $(BUILD)/native-window.lib $(NATIVE_ENTRY)
	$(LINKEFI) /map:$(BUILD)/menu.map /out:$@ $^
$(BUILD)/buffer_entry.obj $(BUILD)/android_efi.obj $(BUILD)/trial_bridge.obj: private EFI_F += -Dtrace=board_trace
$(BUILD)/touch_fixup.obj: private EFI_F += -include efi/fdt_environment.h
$(BUILD)/TOUCH.EFI: $(COMMON) $(BUILD)/touch_driver.obj $(BUILD)/touch_fixup.obj $(FDT_OBJS)
	$(filter-out /subsystem:efi_application,$(LINKEFI)) /subsystem:efi_boot_service_driver /map:$(BUILD)/touch.map /out:$@ $^
$(BUILD)/trial_bridge.obj: $(BUILD)/trial_payload.h $(BUILD)/touch_payload.h
$(BUILD)/TB323FU-TRIAL.EFI: $(COMMON) $(BUILD)/buffer_entry.obj $(BUILD)/console.obj \
    $(BUILD)/trial_bridge.obj $(BUILD)/trial_trace.obj $(BUILD)/android_state.obj $(BUILD)/android_efi.obj
	$(LINKEFI) /map:$(BUILD)/entry.map /out:$@ $^
