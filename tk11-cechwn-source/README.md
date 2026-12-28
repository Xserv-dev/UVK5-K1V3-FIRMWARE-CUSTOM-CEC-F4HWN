# CECHWN port for Quansheng TK11

This is a separate TK11 firmware target based on the user-supplied Fagci
`tk11-fw-main` source. The existing UV-K1/UV-K5 V3 CECHWN target is unchanged.
The TK11 build uses the base's AP8048 startup, native radio/display/keypad
drivers, and linker layout rather than the PY32F071 drivers in the repository
root.

The TK11 board uses dual BK4819-family radios and its own HF converter; it
does not have the SI4735 hardware required by CECHWN's SI4735-specific HF
mode. Those SI4735-only features are intentionally excluded from this target.

## Build

The firmware project is self-contained in this folder: its CMake configuration,
ARM toolchain configuration, linker scripts, CMSIS headers, driver library, and
firmware sources are all included. Install CMake 3.22 or newer, Ninja, and the
GNU Arm Embedded Toolchain (`arm-none-eabi-gcc`, `arm-none-eabi-objcopy`, and
`arm-none-eabi-size`) and make them available on `PATH`.

Run the matching build script from this folder (or invoke it by its full path):

```powershell
.\buildfirmware.bat
```

```sh
sh ./buildfirmware.sh
```

You can also configure and build manually with `cmake -S . -B build -G Ninja`
followed by `cmake --build build`.
All generated CMake files and build artifacts stay under this folder's `build`
directory. The output image is `build/tk11-cechwn.bin`. It is only a build
artifact; use a TK11-compatible flashing method and verify the image before
flashing physical hardware.

## Port status

The VFO home screen now follows CECHWN's inverted status strip and two-row
frequency layout, and the Settings and receiver menus use its carousel-style
presentation. Display settings include optional battery-percent text, LCD
inversion, and a list-style menu option. TK11-native receiver state, keypad
navigation, and drivers are retained. The `CECHWN tools` submenu launches the
base's TK11-native spectrum analyzer, HF scan, multi-band scan, panorama,
frequency counter, findings list, and receive-only SSTV/APRS decoders; these
feature screens retain their TK11-native layouts.
The VFO rows show a right-pointing marker on the active VFO and its selected
filter as F1-F7 (F7+ above 1 GHz).

On the VFO screen, press `#` to arm the function modifier (`F` appears before
`CECHWN`), then press `*` to open the Apps menu. It launches the TK11-native
tools listed above. External F4HWN `.app` overlays are not executable on this
target yet: their resident API and RAM ABI are different, and their existing
flash pool has not been validated against TK11 storage.

SSTV auto-detects Robot 36/72, Martin M1/M2, and Scottie S1/S2/DX. APRS
displays the latest four valid AX.25 UI frames. Both use the selected VFO's
FM audio. No SSTV or APRS transmission path is included. Their shared audio
capture configures the AP8048 ADC for 48 kHz and decimates to 9.6 kHz; the
FM1/FM2-to-VFO mapping still needs validation on a physical TK11. The receiver
opens the selected VFO's audio
gate while either decoder is active, then restores its prior squelch setting
on exit.

SI4735-only HF support is excluded. F4HWN multiboot and overlay-app
installation are also disabled:
their current external-flash partition overlaps TK11 channel/calibration
storage and their boot path depends on PY32-specific flash routines. The
TK11-native single-image update path and existing SPI-NOR data layout are
preserved.

`BASE_README.md` and `docs/tk11-hardware.md` retain the base firmware's
documentation. The source archive did not include a project-wide license;
its original file headers and the vendored printf license are preserved.
