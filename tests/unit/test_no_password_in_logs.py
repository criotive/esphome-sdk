"""No log line of the components that hold a password may take one, or what carries it, as an argument."""

import re
import unittest
from pathlib import Path

_SDK = Path(__file__).resolve().parent.parent.parent
_COMPONENTS = ("ciotcfg", "dashboard_auth", "local_password", "setup_bluetooth", "setup_wifi")
_CALL = re.compile(r"\bESP_LOG\w+\s*\(")
_STRING = re.compile(r'"(?:\\.|[^"\\])*"')
# Counts, versions and yes-or-no answers about them.
_HARMLESS = re.compile(r"static_cast<unsigned>\([^;]*?\)|\w*generation_?\b|\w*version_?\b|payload_length|get_ap\(\)\.get_ssid\(\)|password_\.load\(\) != nullptr|local_password_now\(\) != nullptr|open_with_password_")
_SECRET = re.compile(r"password|networks?_?\b|payload|command\[|x\[|root\[|target_|joined|ssid|username", re.IGNORECASE)


def _arguments(text: str) -> list[str]:
    """What each log call prints, without its literal text."""
    calls = []
    for match in _CALL.finditer(text):
        depth, end = 1, match.end()
        code = _STRING.sub(lambda literal: '"' + " " * (len(literal[0]) - 2) + '"', text[end:])
        for length, character in enumerate(code):
            depth += (character == "(") - (character == ")")
            if depth == 0:
                calls.append(code[:length])
                break
    return calls


def _leaks(text: str) -> list[str]:
    return [call for call in _arguments(text) if _SECRET.search(_HARMLESS.sub("", call))]


class NoPasswordInLogsTest(unittest.TestCase):
    def test_the_check_sees_a_password(self) -> None:
        self.assertTrue(_leaks('ESP_LOGD(TAG, "(%s)", network.password);'))
        self.assertTrue(_leaks('ESP_LOGCONFIG(TAG,\n  "a"\n  "b: %s", this->target_.password);'))
        self.assertTrue(_leaks('ESP_LOGW(TAG, "%s", command["password"].as<const char *>());'))
        self.assertFalse(_leaks('ESP_LOGW(TAG, "password (invalid)");'))

    def test_the_components(self) -> None:
        for name in _COMPONENTS:
            sources = [path for path in (_SDK / "components" / name).iterdir() if path.suffix in (".h", ".cpp")]
            self.assertTrue(sources, name)
            for path in sources:
                self.assertEqual(_leaks(path.read_text()), [], path.name)

    def test_the_commands(self) -> None:
        text = (_SDK / "modules" / "criotive_mqtt.yaml").read_text()
        self.assertNotRegex(text, r"ESP_LOG|logger\.log")


if __name__ == "__main__":
    unittest.main()
