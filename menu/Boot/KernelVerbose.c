#include "Boot/KernelVerbose.h"
STATIC BOOLEAN mEnabled;

VOID KernelVerboseSet(IN BOOLEAN Enabled) { mEnabled = Enabled; }

BOOLEAN KernelVerboseAppend(IN OUT OABL_BUFFER *Options) {
  STATIC CONST CHAR8 Word[] = "verbose";
  BOOLEAN HasText = Options->Len != 0;
  UINTN Index;
  if (!mEnabled) return TRUE;
  if (Options->Len > MAX_UINTN - ((HasText ? 2u : 0u) + sizeof Word * 2))
    return FALSE;
  if (Options->Len >= 2) Options->Len -= 2;
  if (HasText && !BufferAppendLe16(Options, ' ')) return FALSE;
  for (Index = 0; Word[Index]; Index++)
    if (!BufferAppendLe16(Options, (UINT8)Word[Index])) return FALSE;
  return BufferAppendLe16(Options, 0);
}
