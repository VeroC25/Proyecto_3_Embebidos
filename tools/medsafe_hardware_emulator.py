"""Ejecuta la máquina de estados C++ con hardware virtual."""

from contextlib import contextmanager
import json
from pathlib import Path
import subprocess
from tempfile import TemporaryDirectory
from time import monotonic_ns

ROOT = Path(__file__).resolve().parents[1]


def build_hardware_emulator(output):
    subprocess.run(
        ["g++", "-std=c++17", "-Wall", "-Wextra", "-I", str(ROOT / "include"),
         str(ROOT / "tools/medsafe_virtual_hardware.cpp"),
         str(ROOT / "src/medsafe_state_machine.cpp"),
         str(ROOT / "src/medsafe_types.cpp"), "-o", str(output)],
        check=True,
    )


class HardwareEmulator:
    def __init__(self, process):
        self.process = process
        self.started_ns = monotonic_ns()
        self.step(now=1)

    def step(self, action="tick", value=0, *, now=None):
        return self.exchange(f"{action} {value}", now)

    def set_sensors(self, temperature, inside, outside, *, now=None):
        self.exchange(f"sensors {temperature:.6f} {inside:.6f} {outside:.6f}", now)

    def exchange(self, command, now):
        if now is None:
            now = 1 + (monotonic_ns() - self.started_ns) // 1_000_000
        self.process.stdin.write(f"{now & 0xFFFFFFFF} {command}\n")
        self.process.stdin.flush()
        line = self.process.stdout.readline()
        if not line:
            raise RuntimeError("El emulador físico se cerró sin devolver su estado")
        snapshot = json.loads(line)
        accepted = snapshot.pop("accepted")
        self.snapshot = snapshot
        return accepted


@contextmanager
def launch_hardware(executable, scenario="normal", temperature=24, inside=25, outside=60):
    with subprocess.Popen(
        [str(executable), scenario, f"{temperature:.6f}", f"{inside:.6f}", f"{outside:.6f}"],
        stdin=subprocess.PIPE, stdout=subprocess.PIPE, text=True,
    ) as process:
        try:
            yield HardwareEmulator(process)
        finally:
            process.stdin.close()


@contextmanager
def emulate_hardware(args):
    with TemporaryDirectory() as directory:
        executable = Path(directory) / "medsafe-hardware"
        build_hardware_emulator(executable)
        with launch_hardware(executable, args.scenario, args.temperature,
                             args.light_inside, args.light_outside) as hardware:
            yield hardware


def add_hardware_options(parser):
    parser.add_argument("--scenario", choices=("normal", "stalled", "switch-conflict"),
                        default="normal")
    parser.add_argument("--temperature", type=float, default=24)
    parser.add_argument("--light-inside", type=float, default=25)
    parser.add_argument("--light-outside", type=float, default=60)


def validate_hardware_options(parser, args):
    for name, lower, upper in (
        ("temperature", -40, 125), ("light_inside", 0, 100), ("light_outside", 0, 100),
    ):
        if not lower <= getattr(args, name) <= upper:
            parser.error(f"--{name.replace('_', '-')} debe estar entre {lower} y {upper}")
