/* Stands in for the recompiled nfs5.exe while it does not exist yet: build/nfspu_extract runs only
   nfs5.dll's DllMain on nfs5.exe (NFS_EXTRACT_PATCHES) to learn what the patch changes, before the game
   code is generated. Linked by runtime/build.sh with EXTRACT=1. */
#include "functable.h"

const GuestFunc GUEST_FUNCS_main[1] = {{0, 0}};
const unsigned GUEST_FUNCS_main_COUNT = 0;
const unsigned char NFS5_PATCH_BLOB[1] = {0};
const unsigned NFS5_PATCH_BLOB_SIZE = 0;
