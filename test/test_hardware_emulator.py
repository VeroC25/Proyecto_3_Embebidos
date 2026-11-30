from pathlib import Path
import sys
from tempfile import TemporaryDirectory
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
from medsafe_hardware_emulator import build_hardware_emulator, launch_hardware


class VirtualHardwareTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        temporary = TemporaryDirectory()
        cls.addClassCleanup(temporary.cleanup)
        cls.executable = Path(temporary.name) / "hardware"
        build_hardware_emulator(cls.executable)

    def test_light_confirmation_warning_and_automatic_close(self):
        with launch_hardware(self.executable) as hardware:
            self.assertTrue(hardware.step("open", now=2))
            hardware.step(now=802)
            self.assertEqual(hardware.snapshot["lidState"], "OPEN")
            hardware.set_sensors(24, 80, 60, now=803)
            self.assertTrue(hardware.snapshot["lightAlarm"])
            hardware.step(now=5802)
            self.assertEqual(hardware.snapshot["lidState"], "OPEN")
            hardware.step(now=5803)
            self.assertEqual(hardware.snapshot["lidState"], "WARNING")
            self.assertTrue(hardware.snapshot["warningActive"])
            hardware.step(now=7802)
            self.assertEqual(hardware.snapshot["lidState"], "WARNING")
            hardware.step(now=7803)
            self.assertEqual(hardware.snapshot["lidState"], "CLOSING")
            self.assertFalse(hardware.snapshot["warningActive"])
            hardware.step(now=8603)
            self.assertEqual(hardware.snapshot["lidState"], "CLOSED")
            self.assertTrue(hardware.snapshot["closedSwitch"])

    def test_temperature_alarm_and_threshold_update(self):
        with launch_hardware(self.executable) as hardware:
            self.assertFalse(hardware.snapshot["temperatureAlarm"])
            hardware.set_sensors(35.5, 25, 95, now=2)
            self.assertEqual(hardware.snapshot["temperatureC"], 35.5)
            self.assertEqual(hardware.snapshot["lightOutsidePct"], 95)
            self.assertTrue(hardware.snapshot["temperatureAlarm"])
            self.assertTrue(hardware.snapshot["alarmActive"])
            self.assertTrue(hardware.step("temperature", 40, now=3))
            self.assertFalse(hardware.snapshot["temperatureAlarm"])
            self.assertFalse(hardware.snapshot["alarmActive"])

    def test_stalled_servo_times_out(self):
        with launch_hardware(self.executable, scenario="stalled") as hardware:
            self.assertTrue(hardware.step("open", now=2))
            hardware.step(now=3001)
            self.assertEqual(hardware.snapshot["lidState"], "OPENING")
            self.assertFalse(hardware.snapshot["lidConfirmed"])
            hardware.step(now=3002)
            self.assertEqual(hardware.snapshot["lidState"], "FAULT")
            self.assertFalse(hardware.snapshot["openSwitch"])
            self.assertEqual(hardware.snapshot["lidPositionPct"], 0)
            self.assertTrue(hardware.snapshot["alarmActive"])

    def test_conflicting_limit_switches(self):
        with launch_hardware(self.executable, scenario="switch-conflict") as hardware:
            self.assertEqual(hardware.snapshot["lidState"], "FAULT")
            self.assertTrue(hardware.snapshot["openSwitch"])
            self.assertTrue(hardware.snapshot["closedSwitch"])
            self.assertFalse(hardware.snapshot["lidConfirmed"])
            self.assertFalse(hardware.step("open", now=2))
