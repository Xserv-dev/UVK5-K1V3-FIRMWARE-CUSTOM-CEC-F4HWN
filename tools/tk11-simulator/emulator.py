#!/usr/bin/env python3
"""Local AP8048/Cortex-M3 emulator for raw Quansheng TK11 application images."""

from __future__ import annotations

import argparse
import base64
import json
import threading
import time
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path
from urllib.parse import unquote, urlsplit

from unicorn import (
    UC_ARCH_ARM,
    UC_HOOK_CODE,
    UC_HOOK_MEM_INVALID,
    UC_MODE_MCLASS,
    UC_MODE_THUMB,
    Uc,
    UcError,
)
from unicorn.arm_const import (
    UC_ARM_REG_LR,
    UC_ARM_REG_PC,
    UC_ARM_REG_PRIMASK,
    UC_ARM_REG_R0,
    UC_ARM_REG_R1,
    UC_ARM_REG_R2,
    UC_ARM_REG_R3,
    UC_ARM_REG_R4,
    UC_ARM_REG_R5,
    UC_ARM_REG_R6,
    UC_ARM_REG_R7,
    UC_ARM_REG_R8,
    UC_ARM_REG_R9,
    UC_ARM_REG_R10,
    UC_ARM_REG_R11,
    UC_ARM_REG_R12,
    UC_ARM_REG_SP,
    UC_ARM_REG_XPSR,
)

FLASH_SIZE = 2 * 1024 * 1024
FLASH_BASE = 0
APP_BASE = 0x8000
APP_LIMIT = 480 * 1024
RAM_BASE = 0x20000000
RAM_SIZE = 64 * 1024
MMIO_BASE = 0x40000000
MMIO_SIZE = 0x100000
BITBAND_BASE = 0x42000000
BITBAND_SIZE = 0x02000000
ROM_BASE = 0x7C0000
ROM_SIZE = 0x40000
TRAMPOLINE = 0x1FFF00
SLICE_INSTRUCTIONS = 10_000
MAX_UPLOAD = APP_LIMIT
WEB_ROOT = Path(__file__).resolve().parent

GPIO_A_OUT = 0x40002004
GPIO_B_IN = 0x40002028
GPIO_B_OUT = 0x4000202C
GPIO_C_OUT = 0x40002054
SPIM_TX = 0x40011004
SPIM_STATUS = 0x40011020
ADC_DATA = 0x4002100C
TIMER0_CONTROL = 0x4001B000
CLOCK_STATUS_ALIAS_OFFSET = 0x3E0400

REGISTER_IDS = [
    UC_ARM_REG_R0,
    UC_ARM_REG_R1,
    UC_ARM_REG_R2,
    UC_ARM_REG_R3,
    UC_ARM_REG_R4,
    UC_ARM_REG_R5,
    UC_ARM_REG_R6,
    UC_ARM_REG_R7,
    UC_ARM_REG_R8,
    UC_ARM_REG_R9,
    UC_ARM_REG_R10,
    UC_ARM_REG_R11,
    UC_ARM_REG_R12,
    UC_ARM_REG_SP,
    UC_ARM_REG_LR,
    UC_ARM_REG_PC,
    UC_ARM_REG_XPSR,
    UC_ARM_REG_PRIMASK,
]

KEY_MATRIX = {
    "MENU": (9, 20),
    "1": (9, 21),
    "4": (9, 22),
    "7": (9, 26),
    "LEFT": (8, 20),
    "2": (8, 21),
    "5": (8, 22),
    "8": (8, 26),
    "RIGHT": (6, 20),
    "3": (6, 21),
    "6": (6, 22),
    "9": (6, 26),
    "EXIT": (5, 20),
    "*": (5, 21),
    "0": (5, 22),
    "#": (5, 26),
    "V/M": (4, 20),
    "A/B": (4, 21),
    "BAND": (4, 22),
}
SIDE_KEYS = {"SIDE1": 20, "SIDE2": 21}
KEY_NAMES = set(KEY_MATRIX) | set(SIDE_KEYS) | {"PTT1", "PTT2"}


class ST7565:
    def __init__(self) -> None:
        self.frame = bytearray(128 * 8)
        self.page = 0
        self.column = 0
        self.column_high = 0
        self.display_on = False
        self.inverted = False

    def command(self, value: int) -> None:
        value &= 0xFF
        if value == 0xE2:
            self.page = 0
            self.column = 0
        elif value & 0xF8 == 0xB0:
            self.page = value & 0x07
        elif value & 0xF0 == 0x10:
            self.column_high = (value & 0x0F) << 4
            self.column = self.column_high | (self.column & 0x0F)
        elif value & 0xF0 == 0x00:
            self.column = self.column_high | (value & 0x0F)
        elif value == 0xA6:
            self.inverted = False
        elif value == 0xA7:
            self.inverted = True
        elif value == 0xAF:
            self.display_on = True
        elif value == 0xAE:
            self.display_on = False

    def data(self, value: int) -> None:
        column = self.column - 4
        if 0 <= self.page < 8 and 0 <= column < 128:
            self.frame[self.page * 128 + column] = value & 0xFF
        self.column += 1


class Tk11Machine:
    def __init__(self) -> None:
        self.lock = threading.RLock()
        self.stop_event = threading.Event()
        self.thread: threading.Thread | None = None
        self.firmware = b""
        self.firmware_name = ""
        self.flash = bytearray()
        self.uc: Uc | None = None
        self.registers: dict[int, int] = {}
        self.bk_registers = [[0] * 128 for _ in range(2)]
        self.display = ST7565()
        self.pressed_keys: set[str] = set()
        self.pending_gpio_irq = False
        self.clock_status_reads = 0
        self.cpu_fault: str | None = None
        self.cycles = 0
        self.booted = False
        self.lcd_backlight = False
        self.torch_on = False
        self.rx_led_on = False
        self.bk_active: int | None = None
        self.bk_clock = False
        self.bk_bits: list[int] = []
        self.bk_reading = False
        self.bk_read_value = 0
        self.bk_read_position = -1
        self.bk_register = 0
        self.bk_write_value = 0
        self._flash_new_image(b"", "")

    @staticmethod
    def validate_firmware(image: bytes) -> tuple[int, int]:
        if not image:
            raise ValueError("The BIN image is empty.")
        if len(image) < 0x104:
            raise ValueError("Image is too short to contain the TK11 vector table and reset code.")
        if len(image) > MAX_UPLOAD:
            raise ValueError(f"Image exceeds the AP8048 application flash region ({MAX_UPLOAD} bytes).")
        initial_sp = int.from_bytes(image[0:4], "little")
        reset_vector = int.from_bytes(image[4:8], "little")
        reset_pc = reset_vector & ~1
        if reset_vector & 1 == 0:
            raise ValueError("Reset vector is not a Thumb address.")
        if not RAM_BASE <= initial_sp <= RAM_BASE + RAM_SIZE or initial_sp & 3:
            raise ValueError(f"Initial stack pointer 0x{initial_sp:08X} is outside AP8048 SRAM.")
        if not APP_BASE <= reset_pc < APP_BASE + len(image):
            raise ValueError(f"Reset vector 0x{reset_vector:08X} is outside the uploaded application image.")
        return initial_sp, reset_vector

    def load_firmware(self, image: bytes, name: str) -> None:
        self.validate_firmware(image)
        self.stop()
        with self.lock:
            self._flash_new_image(image, name)

    def _flash_new_image(self, image: bytes, name: str) -> None:
        self.firmware = image
        self.firmware_name = Path(unquote(name)).name[:160] if name else "firmware.bin"
        self.flash = bytearray(b"\xff") * FLASH_SIZE
        self.flash[APP_BASE:APP_BASE + len(image)] = image
        self._reset_cpu()

    def _reset_cpu(self) -> None:
        self.uc = Uc(UC_ARCH_ARM, UC_MODE_THUMB | UC_MODE_MCLASS)
        self.uc.mem_map(FLASH_BASE, FLASH_SIZE)
        self.uc.mem_write(FLASH_BASE, bytes(self.flash))
        self.uc.mem_map(RAM_BASE, RAM_SIZE)
        self.uc.mem_map(ROM_BASE, ROM_SIZE)
        self.uc.mmio_map(MMIO_BASE, MMIO_SIZE, self._mmio_read, None, self._mmio_write, None)
        self.uc.mmio_map(BITBAND_BASE, BITBAND_SIZE, self._bitband_read, None, self._bitband_write, None)
        self.uc.mem_map(0xE000E000, 0x2000)
        self.uc.mem_write(TRAMPOLINE, b"\x00\xBE")

        self.registers = {SPIM_STATUS: 0x80, ADC_DATA: 0x1000 | 3000}
        self.bk_registers = [[0] * 128 for _ in range(2)]
        self.display = ST7565()
        self.pressed_keys.clear()
        self.pending_gpio_irq = False
        self.clock_status_reads = 0
        self.cpu_fault = None
        self.cycles = 0
        self.booted = False
        self.lcd_backlight = False
        self.torch_on = False
        self.rx_led_on = False
        self.bk_active = None
        self.bk_clock = False
        self.bk_bits = []
        self.bk_reading = False
        self.bk_read_value = 0
        self.bk_read_position = -1
        self.bk_register = 0
        self.bk_write_value = 0
        self.uc.hook_add(UC_HOOK_CODE, self._code_hook)
        self.uc.hook_add(UC_HOOK_MEM_INVALID, self._invalid_memory_hook)
        if self.firmware:
            initial_sp, reset_vector = self.validate_firmware(self.firmware)
            self.uc.reg_write(UC_ARM_REG_SP, initial_sp)
            self.uc.reg_write(UC_ARM_REG_PC, reset_vector & ~1)
            self.uc.reg_write(UC_ARM_REG_XPSR, 0x01000000)

    def boot(self) -> None:
        if not self.firmware:
            raise ValueError("Load a TK11 application BIN before booting.")
        if self.cpu_fault:
            raise RuntimeError(self.cpu_fault)
        if self.thread and self.thread.is_alive():
            return
        self.booted = True
        self.stop_event.clear()
        self.thread = threading.Thread(target=self._run, name="tk11-cpu", daemon=True)
        self.thread.start()

    def stop(self) -> None:
        self.stop_event.set()
        thread = self.thread
        if thread and thread.is_alive() and thread is not threading.current_thread():
            thread.join(timeout=3)
            if thread.is_alive():
                raise RuntimeError("The emulated CPU did not stop within 3 seconds.")
        self.thread = None

    def power_cycle(self) -> None:
        self.stop()
        with self.lock:
            if not self.firmware:
                raise ValueError("No firmware image is loaded.")
            image = self.firmware
            name = self.firmware_name
            persisted_flash = self.flash
            self._reset_cpu()
            self.flash = persisted_flash
            self.uc.mem_write(FLASH_BASE, bytes(self.flash))
            self.firmware = image
            self.firmware_name = name

    def set_key(self, name: str, pressed: bool) -> None:
        key = name.upper() if name not in ("*", "#") else name
        if key not in KEY_NAMES:
            raise ValueError(f"Unsupported key: {name}")
        with self.lock:
            was_pressed = key in self.pressed_keys
            if pressed:
                self.pressed_keys.add(key)
            else:
                self.pressed_keys.discard(key)
            if pressed and not was_pressed:
                self.pending_gpio_irq = True

    def _run(self) -> None:
        while not self.stop_event.is_set():
            try:
                self._run_slice()
            except (UcError, RuntimeError, ValueError) as error:
                with self.lock:
                    if not self.cpu_fault:
                        self.cpu_fault = f"{type(error).__name__}: {error}"
                self.stop_event.set()
                return
            time.sleep(0.001)

    def _run_slice(self) -> None:
        if self.uc is None:
            return
        pc = self.uc.reg_read(UC_ARM_REG_PC)
        self.uc.emu_start(pc | 1, FLASH_SIZE, count=SLICE_INSTRUCTIONS)
        with self.lock:
            self.cycles += SLICE_INSTRUCTIONS
        if self.uc.reg_read(UC_ARM_REG_PRIMASK) != 0:
            return
        if self.pending_gpio_irq:
            self.pending_gpio_irq = False
            self._call_vector(0x40)
        if self.registers.get(TIMER0_CONTROL, 0) & 1:
            self._call_vector(0x58)
        self._call_vector(0x3C)

    def _call_vector(self, offset: int) -> None:
        if self.uc is None:
            return
        handler = int.from_bytes(self.uc.mem_read(APP_BASE + offset, 4), "little")
        if handler in (0, 0xFFFFFFFF):
            return
        saved = [self.uc.reg_read(register) for register in REGISTER_IDS]
        self.uc.reg_write(UC_ARM_REG_LR, TRAMPOLINE | 1)
        self.uc.reg_write(UC_ARM_REG_PC, handler & ~1)
        self.uc.emu_start(handler, TRAMPOLINE, count=20_000)
        if self.uc.reg_read(UC_ARM_REG_PC) != TRAMPOLINE:
            raise RuntimeError(f"Interrupt handler at 0x{handler:08X} did not return.")
        for register, value in zip(REGISTER_IDS, saved):
            self.uc.reg_write(register, value)

    def _invalid_memory_hook(self, uc: Uc, access: int, address: int, size: int, value: int, user_data: object) -> bool:
        with self.lock:
            self.cpu_fault = f"Unmapped memory access 0x{address:08X} (size {size}, type {access})."
        return False

    def _code_hook(self, uc: Uc, address: int, size: int, user_data: object) -> None:
        if address == TRAMPOLINE:
            uc.emu_stop()
            return
        if ROM_BASE <= address < ROM_BASE + ROM_SIZE:
            self._handle_rom_call(address)

    def _handle_rom_call(self, address: int) -> None:
        if self.uc is None:
            return
        if address == 0x7C041C:
            result = 0
        elif address == 0x7C0410:
            flash_address = self.uc.reg_read(UC_ARM_REG_R1)
            destination = self.uc.reg_read(UC_ARM_REG_R2)
            length = self.uc.reg_read(UC_ARM_REG_R3)
            if flash_address + length > FLASH_SIZE or destination < RAM_BASE or destination + length > RAM_BASE + RAM_SIZE:
                raise RuntimeError(f"SpiFlashRead range is invalid: 0x{flash_address:08X}, {length} bytes.")
            self.uc.mem_write(destination, bytes(self.flash[flash_address:flash_address + length]))
            result = 0
        elif address == 0x7C0414:
            flash_address = self.uc.reg_read(UC_ARM_REG_R1)
            source = self.uc.reg_read(UC_ARM_REG_R2)
            length = self.uc.reg_read(UC_ARM_REG_R3)
            if flash_address + length > FLASH_SIZE or source < RAM_BASE or source + length > RAM_BASE + RAM_SIZE:
                raise RuntimeError(f"SpiFlashWrite range is invalid: 0x{flash_address:08X}, {length} bytes.")
            data = self.uc.mem_read(source, length)
            for index, byte in enumerate(data):
                self.flash[flash_address + index] &= byte
            self.uc.mem_write(flash_address, bytes(self.flash[flash_address:flash_address + length]))
            result = 0
        elif address == 0x7C0418:
            flash_address = self.uc.reg_read(UC_ARM_REG_R1)
            length = self.uc.reg_read(UC_ARM_REG_R2)
            if flash_address + length > FLASH_SIZE:
                raise RuntimeError(f"SpiFlashErase range is invalid: 0x{flash_address:08X}, {length} bytes.")
            self.flash[flash_address:flash_address + length] = b"\xff" * length
            self.uc.mem_write(flash_address, b"\xff" * length)
            result = 0
        else:
            raise RuntimeError(f"Unsupported AP8048 ROM call at 0x{address:08X}.")
        self.uc.reg_write(UC_ARM_REG_R0, result)
        self.uc.reg_write(UC_ARM_REG_PC, self.uc.reg_read(UC_ARM_REG_LR))
        self.uc.emu_stop()

    def _decode_bitband(self, offset: int) -> tuple[int, int]:
        byte_address = MMIO_BASE + (offset >> 5)
        return byte_address & ~3, ((byte_address & 3) * 8) + ((offset >> 2) & 7)

    def _bitband_read(self, uc: Uc, offset: int, size: int, user_data: object) -> int:
        if offset == CLOCK_STATUS_ALIAS_OFFSET:
            self.clock_status_reads += 1
            return 1 if self.clock_status_reads & 1 else 0
        with self.lock:
            address, bit = self._decode_bitband(offset)
            value = self._read_register(address)
            return (value >> bit) & 1

    def _bitband_write(self, uc: Uc, offset: int, size: int, value: int, user_data: object) -> None:
        with self.lock:
            address, bit = self._decode_bitband(offset)
            mask = 1 << bit
            old = self.registers.get(address, 0)
            new = (old | mask) if value & 1 else (old & ~mask)
            self.registers[address] = new & 0xFFFFFFFF
            self._register_changed(address, old, new)

    def _mmio_read(self, uc: Uc, offset: int, size: int, user_data: object) -> int:
        with self.lock:
            return self._read_register(MMIO_BASE + offset)

    def _read_register(self, address: int) -> int:
        if address == GPIO_B_IN:
            return self._gpio_b_input()
        if address == SPIM_STATUS:
            return self.registers.get(address, 0) | 0x80
        if address == ADC_DATA:
            pressed = self.pressed_keys
            sample = 0 if "PTT2" in pressed else 1300 if "PTT1" in pressed else 3000
            return 0x1000 | sample
        return self.registers.get(address, 0)

    def _mmio_write(self, uc: Uc, offset: int, size: int, value: int, user_data: object) -> None:
        with self.lock:
            address = MMIO_BASE + offset
            mask = (1 << (size * 8)) - 1
            value &= mask
            old = self.registers.get(address, 0)
            self.registers[address] = value
            self._register_changed(address, old, value)

    def _register_changed(self, address: int, old: int, value: int) -> None:
        if address == GPIO_A_OUT:
            self._update_bk_select(old, value)
            self.lcd_backlight = bool(value & (1 << 12))
        elif address == GPIO_B_OUT:
            self._update_gpio_b(old, value)
        elif address == GPIO_C_OUT:
            self.torch_on = bool(value & (1 << 14))
            self.rx_led_on = bool(value & (1 << 13))
        elif address == SPIM_TX:
            self._lcd_transfer(value & 0xFF)
        elif address == ADC_DATA:
            self.registers[address] = 0x1000 | (value & 0x0FFF)

    def _gpio_b_input(self) -> int:
        row_pins = (1 << 20) | (1 << 21) | (1 << 22) | (1 << 26)
        value = self.registers.get(GPIO_B_IN, 0) | row_pins
        output = self.registers.get(GPIO_B_OUT, 0)
        for key in self.pressed_keys:
            if key in KEY_MATRIX:
                scan_pin, input_pin = KEY_MATRIX[key]
                if not output & (1 << scan_pin):
                    value &= ~(1 << input_pin)
            elif key in SIDE_KEYS and output & 0x370 == 0x370:
                value &= ~(1 << SIDE_KEYS[key])
        if self.bk_active is not None and self.bk_reading and self.bk_read_position >= 0:
            bit = (self.bk_read_value >> (15 - min(self.bk_read_position, 15))) & 1
            value = (value & ~(1 << 4)) | (bit << 4)
        return value & 0xFFFFFFFF

    def _update_gpio_b(self, old: int, value: int) -> None:
        old_clock = bool(old & (1 << 5))
        new_clock = bool(value & (1 << 5))
        if self.bk_active is not None and not old_clock and new_clock:
            self._bk_clock_rising(value)
        self.bk_clock = new_clock
        self.lcd_backlight = bool(self.registers.get(GPIO_A_OUT, 0) & (1 << 12))

    def _update_bk_select(self, old: int, value: int) -> None:
        for chip, pin in enumerate((10, 11)):
            was_selected = not bool(old & (1 << pin))
            selected = not bool(value & (1 << pin))
            if selected and not was_selected:
                self.bk_active = chip
                self.bk_bits = []
                self.bk_reading = False
                self.bk_read_position = -1
            elif was_selected and not selected and self.bk_active == chip:
                self.bk_active = None
                self.bk_bits = []
                self.bk_reading = False

    def _bk_clock_rising(self, port_value: int) -> None:
        if self.bk_active is None:
            return
        if self.bk_reading:
            self.bk_read_position += 1
            return
        self.bk_bits.append(1 if port_value & (1 << 4) else 0)
        if len(self.bk_bits) == 8:
            command = self._bits_to_int(self.bk_bits)
            self.bk_register = command & 0x7F
            if command & 0x80:
                self.bk_reading = True
                self.bk_read_position = -1
                self.bk_read_value = self.bk_registers[self.bk_active][self.bk_register]
        elif len(self.bk_bits) == 24:
            value = self._bits_to_int(self.bk_bits[8:24])
            self.bk_registers[self.bk_active][self.bk_register] = value

    @staticmethod
    def _bits_to_int(bits: list[int]) -> int:
        value = 0
        for bit in bits:
            value = (value << 1) | bit
        return value

    def _lcd_transfer(self, value: int) -> None:
        with self.lock:
            port = self.registers.get(GPIO_B_OUT, 0)
            if port & (1 << 3):
                return
            if port & (1 << 2):
                self.display.data(value)
            else:
                self.display.command(value)

    def state(self) -> dict[str, object]:
        with self.lock:
            running = bool(self.thread and self.thread.is_alive() and not self.cpu_fault)
            frequencies = [
                (((registers[0x39] << 16) | registers[0x38]) * 10)
                for registers in self.bk_registers
            ]
            return {
                "loaded": bool(self.firmware),
                "name": self.firmware_name,
                "size": len(self.firmware),
                "booted": self.booted,
                "running": running,
                "fault": self.cpu_fault,
                "cycles": self.cycles,
                "display": base64.b64encode(self.display.frame).decode("ascii"),
                "displayOn": self.display.display_on,
                "inverted": self.display.inverted,
                "backlight": self.lcd_backlight,
                "torch": self.torch_on,
                "rxLed": self.rx_led_on,
                "frequencies": frequencies,
            }


machine = Tk11Machine()


class RequestHandler(BaseHTTPRequestHandler):
    server_version = "TK11-Emulator/1"

    def log_message(self, format_string: str, *args: object) -> None:
        return

    def _send_json(self, status: int, payload: dict[str, object]) -> None:
        body = json.dumps(payload).encode("utf-8")
        self.send_response(status)
        self.send_header("Content-Type", "application/json; charset=utf-8")
        self.send_header("Content-Length", str(len(body)))
        self.send_header("Cache-Control", "no-store")
        self.end_headers()
        self.wfile.write(body)

    def do_GET(self) -> None:
        path = urlsplit(self.path).path
        if path == "/api/state":
            self._send_json(200, machine.state())
            return
        relative = unquote(path.lstrip("/")) or "index.html"
        target = (WEB_ROOT / relative).resolve()
        if not target.is_relative_to(WEB_ROOT) or not target.is_file():
            self.send_error(404)
            return
        content_type = "text/html; charset=utf-8" if target.suffix == ".html" else (
            "text/css; charset=utf-8" if target.suffix == ".css" else "text/javascript; charset=utf-8"
        )
        body = target.read_bytes()
        self.send_response(200)
        self.send_header("Content-Type", content_type)
        self.send_header("Content-Length", str(len(body)))
        self.send_header("X-Content-Type-Options", "nosniff")
        self.end_headers()
        self.wfile.write(body)

    def do_POST(self) -> None:
        path = urlsplit(self.path).path
        if path == "/api/load":
            length = self._content_length()
            if length > MAX_UPLOAD:
                self._send_json(413, {"error": f"Image exceeds {MAX_UPLOAD} bytes."})
                return
            image = self.rfile.read(length)
            name = self.headers.get("X-Firmware-Name", "firmware.bin")
            try:
                machine.load_firmware(image, name)
            except ValueError as error:
                self._send_json(400, {"error": str(error)})
                return
            except RuntimeError as error:
                self._send_json(409, {"error": str(error)})
                return
            self._send_json(200, machine.state())
            return
        if path == "/api/boot":
            try:
                machine.boot()
            except (RuntimeError, ValueError) as error:
                self._send_json(409, {"error": str(error)})
                return
            self._send_json(200, machine.state())
            return
        if path == "/api/power-cycle":
            try:
                machine.power_cycle()
            except (RuntimeError, ValueError) as error:
                self._send_json(409, {"error": str(error)})
                return
            self._send_json(200, machine.state())
            return
        if path == "/api/key":
            try:
                payload = self._read_json()
                machine.set_key(payload.get("key", ""), bool(payload.get("pressed")))
            except (ValueError, json.JSONDecodeError) as error:
                self._send_json(400, {"error": str(error)})
                return
            self._send_json(200, machine.state())
            return
        self.send_error(404)

    def _content_length(self) -> int:
        value = self.headers.get("Content-Length", "")
        try:
            length = int(value)
        except ValueError:
            raise ValueError("Content-Length must be an integer.") from None
        if length < 0:
            raise ValueError("Content-Length cannot be negative.")
        return length

    def _read_json(self) -> dict[str, object]:
        length = self._content_length()
        if length > 4096:
            raise ValueError("Request body is too large.")
        payload = json.loads(self.rfile.read(length))
        if not isinstance(payload, dict):
            raise ValueError("JSON request body must be an object.")
        return payload


def main() -> None:
    parser = argparse.ArgumentParser(description="Run the local Quansheng TK11 firmware emulator.")
    parser.add_argument("--host", default="127.0.0.1", help="Bind address (default: localhost only).")
    parser.add_argument("--port", type=int, default=8765, help="HTTP port (default: 8765).")
    args = parser.parse_args()
    if args.host not in ("127.0.0.1", "localhost", "::1"):
        parser.error("The emulator must bind to loopback; remote access is not supported.")
    server = ThreadingHTTPServer((args.host, args.port), RequestHandler)
    print(f"TK11 emulator ready at http://{args.host}:{args.port}/")
    try:
        server.serve_forever()
    except KeyboardInterrupt:
        pass
    finally:
        server.server_close()
        machine.stop()


if __name__ == "__main__":
    main()
