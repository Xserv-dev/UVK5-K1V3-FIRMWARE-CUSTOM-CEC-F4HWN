import struct
import time
import unittest

from emulator import ADC_DATA, APP_BASE, RAM_BASE, ST7565, Tk11Machine


def tiny_firmware() -> bytes:
    image = bytearray(0x10C)
    struct.pack_into("<II", image, 0, RAM_BASE + 0x2000, APP_BASE + 0x101)
    struct.pack_into("<HHHHI", image, 0x100, 0x202A, 0x4901, 0x6008, 0xE7FE, RAM_BASE + 0x20)
    return bytes(image)


class FirmwareValidationTests(unittest.TestCase):
    def test_accepts_thumb_application_with_sram_stack(self) -> None:
        initial_sp, reset_vector = Tk11Machine.validate_firmware(tiny_firmware())
        self.assertEqual(initial_sp, RAM_BASE + 0x2000)
        self.assertEqual(reset_vector, APP_BASE + 0x101)

    def test_rejects_bad_vector_table(self) -> None:
        with self.assertRaisesRegex(ValueError, "too short"):
            Tk11Machine.validate_firmware(b"\x00" * 8)

        image = bytearray(tiny_firmware())
        struct.pack_into("<I", image, 4, APP_BASE + 0x100)
        with self.assertRaisesRegex(ValueError, "Thumb"):
            Tk11Machine.validate_firmware(bytes(image))

    def test_executes_uploaded_thumb_firmware(self) -> None:
        machine = Tk11Machine()
        try:
            machine.load_firmware(tiny_firmware(), "test.bin")
            machine.boot()
            deadline = time.monotonic() + 2
            while time.monotonic() < deadline:
                if machine.uc.mem_read(RAM_BASE + 0x20, 4) == b"\x2a\x00\x00\x00":
                    break
                time.sleep(0.01)
            self.assertEqual(machine.uc.mem_read(RAM_BASE + 0x20, 4), b"\x2a\x00\x00\x00")
            self.assertIsNone(machine.cpu_fault)
        finally:
            machine.stop()


class PeripheralModelTests(unittest.TestCase):
    def test_st7565_page_data_and_display_commands(self) -> None:
        display = ST7565()
        display.command(0xAF)
        display.command(0xB0)
        display.command(0x10)
        display.command(0x04)
        display.data(0x81)
        self.assertTrue(display.display_on)
        display.command(0xA7)
        self.assertTrue(display.inverted)
        display.command(0xA6)
        self.assertFalse(display.inverted)
        self.assertEqual(display.frame[0], 0x81)

    def test_matrix_key_pulls_scanned_input_low(self) -> None:
        machine = Tk11Machine()
        try:
            machine.set_key("1", True)
            self.assertEqual(machine._gpio_b_input() & (1 << 21), 0)
            machine.set_key("1", False)
            self.assertNotEqual(machine._gpio_b_input() & (1 << 21), 0)
        finally:
            machine.stop()

    def test_ptt_buttons_change_adc_sample(self) -> None:
        machine = Tk11Machine()
        try:
            machine.set_key("PTT1", True)
            self.assertEqual(machine._read_register(ADC_DATA) & 0x0FFF, 1300)
            machine.set_key("PTT1", False)
            machine.set_key("PTT2", True)
            self.assertEqual(machine._read_register(ADC_DATA) & 0x0FFF, 0)
        finally:
            machine.stop()


if __name__ == "__main__":
    unittest.main()
