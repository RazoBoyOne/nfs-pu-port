# Tables for nfs5.exe of the community patch 1.06

Addresses only, no game code: relocation slots and function entry points of `nfs5.exe`
(Verok's patch 1.06), as `recomp/synth_relocs.py` and `recomp/nfs5_seeds.py` made them from the
original `Porsche.exe` and a Ghidra function list. With them, `recomp/build_nfs5.sh` needs only the
patched game (`nfs5.exe`, `nfs5.dll`, the Glide driver), not `Porsche.exe` or Ghidra.

`SHA256SUMS` holds the files these tables belong to. `patches.bin` is what `nfs5.dll` writes into
`nfs5.exe` with the port's `nfs5.ini` (`ThrashDriver=nglide`, `CpuLimit=2000`); the build checks it.
To regenerate the tables: `NFS_FROM_PORSCHE=1 recomp/build_nfs5.sh`.
