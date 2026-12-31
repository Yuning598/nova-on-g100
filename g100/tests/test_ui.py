"""Offline DC-G100 1.31 UI regression tests. No camera or firmware required."""
import struct
import unittest
from pathlib import Path

from elftools.elf.elffile import ELFFile
from unicorn import Uc, UC_ARCH_ARM, UC_HOOK_CODE, UC_MODE_THUMB
from unicorn.arm_const import (UC_ARM_REG_LR, UC_ARM_REG_PC, UC_ARM_REG_SP,
                               UC_ARM_REG_R0, UC_ARM_REG_R1, UC_ARM_REG_R2, UC_ARM_REG_R3)

OBJ = Path(__file__).resolve().parents[1] / 'source' / 'obj'
RECORD, INDEX, MANAGER = 0x7000000, 0x7000100, 0x7000200
STOP, STACK = 0x7001000, 0x701fff0
DISPLAY, SURFACE = 0x861fa30 + 0x2c, 0x8640f08
FB0, FB1, FB2 = 0x8800000, 0x9000000, 0x9800000
PITCH = 1280 * 4
SIZE = PITCH * 960
SLOT = 0x6de6c5c + 236 * 4
TCB = 0x6dd4068 + 236 * 0x144


class ArmCase(unittest.TestCase):
    image = 'nova.elf'

    def put(self, address, *values):
        self.cpu.mem_write(address, struct.pack('<' + 'I' * len(values), *values))

    def get(self, address):
        return int.from_bytes(self.cpu.mem_read(address, 4), 'little')

    def call(self, function, *args):
        cpu = self.cpu
        cpu.reg_write(UC_ARM_REG_SP, STACK)
        cpu.reg_write(UC_ARM_REG_LR, STOP | 1)
        for reg, value in zip((UC_ARM_REG_R0, UC_ARM_REG_R1, UC_ARM_REG_R2, UC_ARM_REG_R3), args):
            cpu.reg_write(reg, value)
        if len(args) > 4:
            self.put(STACK, *args[4:])
        cpu.emu_start(self.sym[function] | 1, STOP, count=350_000_000 if function == 'render' else 20_000)
        self.assertEqual(cpu.reg_read(UC_ARM_REG_PC), STOP, function)
        return cpu.reg_read(UC_ARM_REG_R0)

    def setUp(self):
        self.cpu = Uc(UC_ARCH_ARM, UC_MODE_THUMB)
        for addr, size in [(0x5385000, 0x6b000), (0x6dd4000, 0x14000), (0x861f000, 0x1000),
                           (0x8640000, 0x1000), (RECORD, 0x20000), (0x4c7a000, 0x1000)]:
            self.cpu.mem_map(addr, size)
        with (OBJ / self.image).open('rb') as stream:
            elf = ELFFile(stream)
            self.sym = {s.name: s['st_value'] for s in elf.get_section_by_name('.symtab').iter_symbols()}
            for seg in elf.iter_segments():
                if seg['p_type'] == 'PT_LOAD':
                    self.cpu.mem_write(seg['p_vaddr'], seg.data())
        self.state = self.sym['S']
        self.put(self.state, 0x31303147, 1, 6, 237, 0xff)
        self.put(self.state + 0x34, 1)  # Menu open, task alive.
        self.put(SLOT, TCB)
        self.put(TCB, 0x54485244)
        self.put(TCB + 0xd8, self.sym['nova_task'] | 1)
        self.put(DISPLAY, MANAGER)
        self.put(MANAGER + 12, 1 << 16)
        self.put(INDEX, 99)
        self.put(SURFACE + 8, 0x03c00500, PITCH, FB0, FB1)
        self.put(self.sym['live'], 1)
        self.cpu.mem_write(0x4c7ad52, bytes.fromhex('7047'))  # Simulate key_release returning.


class Menu(ArmCase):
    def key(self, held, down, up=0):
        self.put(RECORD, held, down, 0, up)
        return self.call('key_filter', RECORD)

    def touch(self, event):
        self.put(RECORD, (479 << 16) | 639, 0, event)
        return self.call('touch_pre', RECORD)

    def test_normal_input(self):
        self.assertEqual(self.call('swap_hold', INDEX), 1)
        self.assertEqual(self.get(INDEX), 1)
        self.assertEqual(self.call('menu_owns_input'), 1)
        self.assertEqual(self.touch(1), 1)
        self.assertEqual(self.touch(2), 1)
        self.assertEqual(self.get(self.sym['touch_down']), 0)
        self.assertEqual(self.key(1, 1), 1)
        self.assertEqual(self.get(self.sym['kq_head']), 1)
        self.assertEqual(self.key(256, 256), 0)
        self.assertEqual(self.get(self.sym['close_req']), 1)

    def test_stale_task(self):
        self.put(SLOT, 0)
        self.assertEqual(self.call('menu_owns_input'), 0)
        self.assertEqual(self.touch(1), 0)
        self.assertEqual(self.key(1, 1), 0)
        self.assertEqual(self.call('swap_hold', INDEX), 0)
        self.assertEqual(self.get(INDEX), 99)

    def test_watchdog(self):
        self.put(self.state + 0x58, 500)
        self.assertEqual(self.call('swap_hold', INDEX), 0)
        self.assertEqual(self.get(INDEX), 99)
        self.assertEqual(self.get(self.state + 0x34), 0)
        self.assertEqual(self.call('menu_owns_input'), 0)

    def fn1(self, live):
        self.put(self.state + 0x34, 0)
        self.assertEqual(self.key(0x80000, 0x80000), 1)
        self.put(self.sym['live'], live)
        self.assertEqual(self.key(0, 0, 0x80000), 1)
        self.assertEqual(self.get(self.sym['open_req']), live)

    def test_fn1_open(self):
        self.fn1(1)

    def test_fn1_lost_live(self):
        self.fn1(0)

    def expect_release(self, index=INDEX):
        self.assertEqual(self.call('swap_hold', index), 0)
        self.assertEqual(self.get(INDEX), 99)
        self.assertEqual(self.get(self.sym['close_req']), 1)

    def test_missing_manager(self):
        self.put(DISPLAY, 0)
        self.expect_release()

    def test_misaligned_manager(self):
        self.put(DISPLAY, MANAGER + 1)
        self.expect_release()

    def test_missing_index(self):
        self.expect_release(0)

    def test_missing_buffer(self):
        self.put(SURFACE + 20, 0)
        self.expect_release()


class Display(ArmCase):
    image = 'ui-test.elf'

    def setUp(self):
        super().setUp()
        self.cpu.mem_map(0x8475000, 0x1000)
        self.cpu.mem_map(0x4f39000, 0x1000)
        # Simulate the ARM cache service; tests inspect the requested ranges.
        self.cache = 0x4f397f4
        self.cpu.mem_write(self.cache, bytes.fromhex('1eff2fe1'))

    def test_second_buffer_replaced(self):
        for fb in (FB0, FB1, FB2):
            self.cpu.mem_map(fb, SIZE)
        # Fixed source pixels isolate the real scaler, band hashing and frame writes.
        self.cpu.mem_write(self.sym['menu_draw'] & ~1, bytes.fromhex('7047'))
        self.cpu.mem_write(self.sym['band'], struct.pack('<I', 0xff123456) * 720 * 12)
        self.assertEqual(self.call('render'), 40)
        self.assertNotEqual(self.get(FB0), 0)
        self.assertTrue(self.cpu.mem_read(FB0, SIZE) == self.cpu.mem_read(FB1, SIZE))
        self.assertEqual(self.call('render'), 0)
        self.put(SURFACE + 20, FB2)
        self.assertEqual(self.call('render'), 40)
        self.assertTrue(self.cpu.mem_read(FB0, SIZE) == self.cpu.mem_read(FB2, SIZE))

    def test_final_evf_row(self):
        ranges = []

        def capture(cpu, addr, size, user):
            ranges.append((cpu.reg_read(UC_ARM_REG_R0), cpu.reg_read(UC_ARM_REG_R1)))

        self.cpu.hook_add(UC_HOOK_CODE, capture, begin=self.cache, end=self.cache)
        self.call('flush_rows', FB0, 0, 959, 1280, 1)
        self.assertEqual(ranges, [(FB0 + SIZE - PITCH, PITCH)])


if __name__ == '__main__':
    unittest.main(verbosity=2)
