#ifndef __BOOT_KERNEL_VERBOSE_H__
#define __BOOT_KERNEL_VERBOSE_H__
#include "Base/Buffer.h"
VOID KernelVerboseSet(IN BOOLEAN Enabled);
BOOLEAN KernelVerboseAppend(IN OUT OABL_BUFFER *Options);
#endif
