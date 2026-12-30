#include "entry.h"

/* No supported tablet provider was identified. This build does not consume
 * a request or open any disk, even if the caller passes a plausible device. */
EFI_STATUS platform_session(EFI_HANDLE image, const EFI_LOADED_IMAGE_PROTOCOL *li,
                            PlatformSession *out) {
    return EFI_UNSUPPORTED;
}
