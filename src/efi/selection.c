#include "firmware.h"
#include "Core/DeviceTree.h"
#include <libfdt.h>

static const char selection_property[]="armada,fabl-selection";
static const char trial_property[]="armada,fabl-trial";

EFI_STATUS selection_dtb(const OABL_BUFFER *source,const LinuxSelection *selection,
                         UINT8 *copy,UINTN capacity) {
    UINTN root;
    if (capacity<source->Len || capacity>0x7fffffff ||
        !DtNodeAtPath(source->Data,source->Len,"/",&root) || root!=0)
        return EFI_COMPROMISED_DATA;

    // Version 1: version and reserved bytes, GPT GUID, catalogue digest, BLS name.
    UINT8 record[84]={1};
    UINTN name_length=AsciiStrLen(selection->entry_id);
    if (!name_length || name_length>=32) return EFI_INVALID_PARAMETER;
    CopyMem(record+4,selection->esp->id,16);
    CopyMem(record+20,selection->catalog_digest,32);
    CopyMem(record+52,selection->entry_id,name_length);

    // The copy may grow. Keep the authenticated source bytes intact.
    ZeroMem(copy,capacity);
    CopyMem(copy,source->Data,source->Len);
    fdt_set_totalsize(copy,(UINT32)capacity);
    int chosen=fdt_subnode_offset(copy,0,"chosen");
    if (chosen==-FDT_ERR_NOTFOUND) chosen=fdt_add_subnode(copy,0,"chosen");
    if (chosen<0) return EFI_COMPROMISED_DATA;
    const char *name=fdt_get_name(copy,chosen,NULL);
    if (!name || !AsciiStrEq(name,"chosen")) return EFI_COMPROMISED_DATA;
    int length;
    if (fdt_getprop(copy,chosen,selection_property,&length) || length!=-FDT_ERR_NOTFOUND ||
        fdt_getprop(copy,chosen,trial_property,&length) || length!=-FDT_ERR_NOTFOUND)
        return EFI_COMPROMISED_DATA;
    int rc=fdt_setprop(copy,chosen,selection_property,record,sizeof(record));
    if (!rc && selection->trial)
        rc=fdt_setprop(copy,chosen,trial_property,selection->catalog_digest,
                       sizeof(selection->catalog_digest));
    if (rc==-FDT_ERR_NOSPACE) return EFI_BUFFER_TOO_SMALL;
    return rc==0 ? EFI_SUCCESS : EFI_COMPROMISED_DATA;
}
