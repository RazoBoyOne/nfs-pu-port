#!/bin/sh
# Double-click to start the native build (rebuild first with runtime/build.sh after updates).
cd "$(dirname "$0")"
NFS_SKIP_MOVIES=1 NFS_LOGFILE=1 exec build/nfspu "NFS PU/Need For Speed - Porsche Unleashed"
