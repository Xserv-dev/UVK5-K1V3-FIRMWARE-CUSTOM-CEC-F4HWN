# Quansheng TK11 Firmware Emulator

This local emulator loads raw TK11 application `.bin` images into virtual
flash, starts the image's Cortex-M3 reset vector, and runs its firmware using
Unicorn. The browser front panel displays the emulated ST7565 framebuffer and
injects keypad, side-key, and PTT inputs into the virtual device.

## Run on Windows

Requires Python 3.10 or later. From this directory, install the pinned Python
dependency and start the local server:

```powershell
py -3 -m pip install -r requirements.txt
py -3 emulator.py
```

Open `http://127.0.0.1:8765` in a browser. The server binds to loopback by
default; it does not expose the emulator to the network. The browser UI needs
the Python server and cannot be opened directly from disk.

Select a `.bin`, choose **Flash virtual device**, and then choose **Boot**.
Use **Power-cycle** to reset the virtual CPU while keeping the loaded image.
Hold keypad or side/PTT buttons to send their inputs to running firmware.

## Emulation scope

- The uploaded image is checked for a usable vector table, Thumb reset vector,
  SRAM stack pointer, and application-flash size before loading.
- The Cortex-M3 executes the uploaded firmware; the AP8048 memory map and
  selected GPIO, timer, ADC, SPI, and bit-band behavior are modeled.
- The ST7565 LCD framebuffer, keypad matrix, indicator outputs, BK4819
  register bus, and basic frequency registers are modeled for the included
  firmware.
- AP8048 clock startup and some peripheral/ROM behavior use approximations.
  RF modulation/reception, audio, and unmodeled radio peripherals are not
  simulated. This is not a cycle-accurate or complete hardware replacement.
- This tool only runs firmware virtually. It does not connect to, program, or
  modify a physical radio. Treat firmware images as untrusted software and
  load only images you trust.

## Tests

```powershell
py -3 -m unittest -v
```
