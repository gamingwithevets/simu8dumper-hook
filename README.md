SimU8.dll hook to dump the ROM into an Intel HEX and binary file.

## How to use
1. Rename the original `SimU8.dll` to `SimU8_.dll` in the emulator install directory.
2. Copy the proxy `SimU8.dll` to the install directory.
3. Run the emulator (it needs to pass all DRM/license checks!) After dumping, a message box will appear.

## Compiling
Run the following command in the root of this repository.
```shell
g++ -m32 -shared -o SimU8.dll hook.cpp -lkernel32 -O2 -Wl,--kill-at -s --static -static-libgcc -static-libstdc++
```
