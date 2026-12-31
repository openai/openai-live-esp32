import contextlib
import importlib.util
import io
import sys
import tempfile
import types
import unittest
from pathlib import Path
from unittest.mock import patch

TOOL = Path(__file__).resolve().parents[1] / "tools/device_console.py"


def forwarded(lines):
    """Run the console against a fake port and return the queued lines it sent."""
    with tempfile.TemporaryDirectory() as directory:
        commands = Path(directory) / "commands"
        writes = []

        class Port:
            in_waiting = 0
            reads = 0

            def __init__(self, **_):
                pass

            def open(self):
                pass

            def close(self):
                pass

            def write(self, data):
                writes.append(data.decode())

            def read(self, _):
                # The console skips anything queued before it connects.
                self.reads += 1
                if self.reads == 1:
                    with commands.open("a") as queue:
                        queue.write("".join(f"{line}\n" for line in lines))
                elif self.reads == 3:
                    raise KeyboardInterrupt
                return b""

        serial = types.SimpleNamespace(Serial=Port, SerialException=OSError)
        spec = importlib.util.spec_from_file_location("device_console", TOOL)
        console = importlib.util.module_from_spec(spec)
        arguments = ["device_console.py", "--port", "fake"]
        arguments += ["--log", str(Path(directory) / "log")]
        arguments += ["--commands", str(commands)]
        with (
            patch.dict(sys.modules, serial=serial),
            patch.object(sys, "argv", arguments),
            patch("os.umask"),
            contextlib.redirect_stdout(io.StringIO()),
        ):
            spec.loader.exec_module(console)
            console.main()
        # The first write is the console's own status request on connect.
        return "".join(writes[1:]).splitlines()


class DeviceConsoleTest(unittest.TestCase):
    def test_forwards_stackchan_diagnostics(self):
        # Every command in the StackChan README's USB diagnostics table.
        lines = [
            "live quiet on",
            "live quiet off",
            "live lights",
            "live toggle",
            "live preconnect-off",
            "live preconnect-on",
            "live status",
            "live lights-demo",
            "live lights off",
            "live lights on",
            "live head pose",
            "live head look 10 15",
            "live head center",
            "live head stop",
        ]
        self.assertEqual(forwarded(lines), lines)

    def test_drops_commands_outside_the_allowlist(self):
        lines = ["live quiet", "live lights blue", "live head look 41 15", "reboot"]
        self.assertEqual(forwarded([*lines, "live stop"]), ["live stop"])


if __name__ == "__main__":
    unittest.main()
