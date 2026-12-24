# Mirrored downloads

Files the build needs from servers that CI cannot always reach. `CMakeModules/CPMUtil.cmake` uses a
file here when its SHA-512 is the one `cpmfile.json` expects, and downloads it otherwise.

| File | From | Licence |
| --- | --- | --- |
| `230326.tar.gz` | [eden-emu/tzdb_to_nx](https://git.eden-emu.dev/eden-emu/tzdb_to_nx/releases) | Public domain (IANA time zone data) |
