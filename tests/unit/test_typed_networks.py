"""Unit tests for the list of typed Wi-Fi networks, on the firmware's own code compiled with g++."""

import subprocess
import tempfile
import unittest
from pathlib import Path

_HERE = Path(__file__).resolve().parent
_COMPONENT = _HERE.parent.parent / "components" / "setup_wifi"


class TypedNetworksTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls) -> None:
        directory = tempfile.TemporaryDirectory()
        cls.addClassCleanup(directory.cleanup)
        cls.cli = Path(directory.name) / "typed_networks_cli"
        source = _HERE / "typed_networks_cli.cpp"
        subprocess.run(
            ["g++", "-std=c++20", "-Wall", "-Werror", f"-I{_COMPONENT}", source, "-o", cls.cli],
            check=True,
        )

    def after(self, *typed: str) -> str:
        """What the last of these networks did to the list, and the list it left."""
        run = subprocess.run(
            [self.cli], input="\n".join(typed), capture_output=True, text=True, check=True
        )
        return run.stdout.splitlines()[-1]

    def test_the_last_one_used_comes_first(self) -> None:
        self.assertEqual(self.after("a 1", "b 2"), "changed b:2 a:1")
        self.assertEqual(self.after("a 1", "b 2", "c 3", "a 1"), "changed a:1 c:3 b:2")

    def test_the_first_one_again_changes_nothing(self) -> None:
        self.assertEqual(self.after("a 1", "b 2", "b 2"), "same b:2 a:1")

    def test_a_new_password_takes_the_place_of_the_old_one(self) -> None:
        self.assertEqual(self.after("a 1", "a 9"), "changed a:9")
        self.assertEqual(self.after("a 1", "b 2", "a 9"), "changed a:9 b:2")

    def test_a_full_list_drops_the_one_unused_for_longest(self) -> None:
        self.assertEqual(self.after("a 1", "b 2", "c 3", "a 1", "d 4"), "changed d:4 a:1 c:3")


if __name__ == "__main__":
    unittest.main()
