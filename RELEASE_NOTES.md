# CECHWN Release Notes

## v8.1

- Bumped the CECHWN firmware version to v8.1.
- Made the F4HWN Spectrum to an Overlay flashable app since   space got narrow
- Added standalone APRS TX and APRS Edit overlay apps for manual APRS beacons.
- Added a standalone APRS RX decoder overlay for live reception without the
  resident APRS feature.
- Enabled resident APRS and restored menu-category navigation in CECHWN.
  Disabled the built-in QR-code menu, external-flash dump/restore and resident
  spectrum analyzer, Sleep and resume-state restoration to fit internal flash;
  the Spectrum overlay app remains available.
- Moved the CEC delay timer to TIM16 so resident APRS can reserve TIM14 for
  9.6 kHz audio sampling.

## v8.0.0

- Updated CECHWN to the upstream F4HWN UV-K5 V3 8.0.0 source, retaining the
  8.0.0 menu, overlay-app platform, spectrum app and other 8.0.0 UI/code.
- Restored CEC SI4735 HF mode through `F + 0`, with AM/LSB/USB/CW, 100 Hz fine
  tuning, PTT-controlled 15 kHz HF scanning, CW decode integration and green
  strong-signal indication.
- `F + 5` launches the F4HWN Spectrum overlay app.
- Preserved CECHWN branding, CPU-clock display, the dotted dual-VFO separator,
  `SetCLK`, normal-VFO `SetDemo`, `SetCW`, and PTT-keyed CW carrier transmit.
- Restored the inverted black status bar on active non-main CECHWN screens.
- CECHWN now replaces the top-right battery icon with the battery percentage.
- CECHWN Main VFO now uses the fixed top status layout:
  `CH`, PTT mode, `CECHWN`, CPU clock and battery percentage.
- CECHWN Main VFO status text uses the smaller 3×5 font.
- Tightened CECHWN status-bar spacing while keeping `CECHWN` centred.
- Matched the compact `CL`/`OP` and battery-percentage text on menu screens;
  menu contents retain normal contrast when display inversion is enabled.
- `SetFnt` now offers fonts 12 and higher (Block/Original, Minecraft and Font 14).
- Uses the 8.0.0 Spectrum overlay for `F + 5`; resident APRS is disabled to
  avoid its timer conflict with CEC.

## v7.2.2

- Added a persistent `SetCLK` option under Radio to select 16, 48 or 72 MHz.
  The selected clock is applied at boot; non-48 MHz settings may affect USB
  recognition.
- Added `SetDemo` under Radio for FM, AM, SSB and CW in the normal VFO, plus
  `SetCW` to select a 300-1100 Hz receive pitch. Holding PTT in CW keys an
  unmodulated carrier.
- Disabled the CEC expert CW keyer in CECHWN; CEC HF receiver CW demodulation
  remains available.

## v7.2.1

- Fixed the boot loop by removing the boot-screen loading-bar update.
- Changed the boot-screen attribution to `kosta-dev`.

## v7.2.0

- Changed the boot-screen attribution to `@xserv-dev`.

## v7.1.9

- Added a selectable CB-style two-tone Roger beep.
- Added an ApeX-style 16-row waterfall history to the F4HWN spectrum analyzer.
- Disabled the animated logo screen saver in CECHWN to fit the waterfall in
  internal flash; the Multiboot feature remains enabled.

## v7.1.8

- Added PTT-controlled HF scanning in 15 kHz steps.
- Added the CECHWN label beside the PTT-mode indicator on the Main VFO screen.
- Refined the separator between the dual-VFO panes as evenly spaced dots.

## v7.1.7

- Shifted the HF SSB/CW frequency display left and repositioned its labels so
  the additional 100 Hz digit fits without overlap. The `*` step selector now
  tracks the shifted digits and can select the final 100 Hz digit for tuning.

## v7.1.6

- Replaced the HF screen's `4` FT8 shortcut with the SI4735-compatible
  `CW Decode` overlay launch. The app samples HF RSSI and leaves the HF
  receiver tuned; a compatible API-level-5 app must be installed separately.

## v7.1.5

- Updated the Apps and Multiboot banners to CECHWN.
- Added a dotted separator between the dual-VFO panes.

## v7.1.3

- Re-enabled the F4HWN `SetFnt` font selector in CECHWN.
- Added Minecraft as Font 13 (`MINECRAFT`) for small text, large labels and
  frequency digits.
- Added Font 14 (`FONT 14`) from the supplied font tables for small text,
  large labels and frequency digits.
- Disabled Fusion Full Watch and overlay stack-information diagnostics in the
  CECHWN preset to preserve internal-flash capacity.
- Corrected the green LED polarity so it illuminates at strong signal levels.
- Renamed the firmware edition and build preset to CECHWN.
- Added a CECHWN startup screen with an inverted version number.

## v7.1.2

- Turn on the green LED when the SI4735 reports a strong signal (34 dBuV / S9
  or higher) in the HF receiver; turn it off when the RSSI drops below the
  threshold.

## v7.1.1

- Extended HF direct frequency entry by one 100 Hz digit in AM and SSB/CW.
  SSB/CW applies the remainder with the BFO. AM accepts the digit and rounds
  to the nearest 1 kHz, matching the SI4735 AM tuning resolution. FM entry is
  unchanged. Pressing `1` outside the BFO field starts an entry prefixed as
  `01.` for shortwave frequencies below 10 MHz.
- Refreshed the HF RSSI/SNR meter periodically and corrected its SI4735
  response-byte handling.
- Applied the inverted status bar to active non-main screens.
- Widened the “Please wait..” box by one pixel on the right.

## v7.1.0

- Replaced CEC's `F` + `5` waterfall with the F4HWN spectrum analyzer.
- Added the graphical SI4735 signal meter and updated the HF startup message.
- Updated the menu status-bar styling.
