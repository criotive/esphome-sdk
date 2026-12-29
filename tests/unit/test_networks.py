"""Unit tests for the Wi-Fi networks a device keeps, on the firmware's own code compiled with g++."""

import subprocess
import tempfile
import unittest
from pathlib import Path

_HERE = Path(__file__).resolve().parent
_COMPONENT = _HERE.parent.parent / "components" / "setup_wifi"


_build = tempfile.TemporaryDirectory()
_CLI = Path(_build.name) / "networks_cli"


def setUpModule() -> None:
    unittest.addModuleCleanup(_build.cleanup)
    subprocess.run(
        ["g++", "-std=c++20", "-Wall", "-Werror", f"-I{_COMPONENT}", _HERE / "networks_cli.cpp", "-o", _CLI],
        check=True,
    )


class DeviceTest(unittest.TestCase):
    def device(self, *commands: tuple[object, ...]) -> list[str]:
        """What the device answers to each command."""
        lines = "\n".join("\t".join(map(str, command)) for command in commands)
        run = subprocess.run([_CLI], input=lines.encode(), capture_output=True, check=True)
        return run.stdout.decode().splitlines()


class OrderTest(DeviceTest):
    def test_current_then_platform_then_typed_then_compiled(self) -> None:
        self.assertEqual(
            self.device(
                ("compiled", "image", "password-i"),
                ("typed", "old", "password-o"),
                ("typed", "new", "password-n"),
                ("list", "one", "password-1", "two", "password-2"),
                ("reached", "two", "password-2"),
                ("order", 0),
            )[-1],
            "two:password-2:3 one:password-1:2 new:password-n:1 old:password-o:1 image:password-i:0 no turns",
        )

    def test_a_network_in_two_places_is_tried_once(self) -> None:
        self.assertEqual(
            self.device(
                ("compiled", "a", "password"), ("list", "a", "password"), ("typed", "a", "password"), ("order", 0)
            )[-1],
            "a:password:3 no turns",
        )

    def test_two_passwords_of_a_name_take_turns_and_keep_the_place(self) -> None:
        answers = self.device(
            ("current", "a", "old-password"),
            ("list", "b", "password", "a", "new-password"),
            ("order", 0),
            ("order", 1),
            ("order", 2),
        )
        self.assertEqual(answers[1], "a:old-password:3 b:password:2 a:new-password:2 turns")
        self.assertEqual(answers[2], "a:new-password:3 b:password:2 a:old-password:2 turns")
        self.assertEqual(answers[3], answers[1])


class ListTest(DeviceTest):
    def test_the_limits(self) -> None:
        longest = [value for i in range(20) for value in (f"{i:032}", f"{i:063}")]
        for networks in ([], ["open", ""], ["a", "12345678"], ["ação-" * 4, "password"], longest):
            self.assertEqual(self.device(("list", *networks)), ["taken"], networks)

    def test_one_bad_network_drops_the_whole_list(self) -> None:
        full = [value for i in range(20) for value in (f"n{i}", "password")]
        for bad in (
            ["", "password"],
            ["n" * 33, "password"],
            ["ã" * 17, "password"],
            ["short", "1234567"],
            ["long", "p" * 64],
            ["na\x01me", "password"],
            ["na\x00me", "password"],
            ["name", "pass\x00word"],
            ["good", "password"],
        ):
            answers = self.device(("list", "kept", "password"), ("list", "good", "password", *bad), ("order", 0))
            self.assertEqual(answers[1:], ["ignored", "kept:password:2 no turns"], bad)
        self.assertEqual(self.device(("list", *full, "one more", "password")), ["ignored"])

    def test_the_network_in_use_stays_when_the_list_drops_or_changes_it(self) -> None:
        before = [("list", "a", "password-1", "b", "password-2"), ("reached", "a", "password-1")]
        self.assertEqual(
            self.device(*before, ("list", "b", "password-2"), ("order", 0))[-1],
            "a:password-1:3 b:password-2:2 no turns",
        )
        self.assertEqual(
            self.device(*before, ("list", "a", "password-9"), ("order", 0))[-1],
            "a:password-1:3 a:password-9:2 turns",
        )
        # Reached through another one: now it goes.
        self.assertEqual(
            self.device(*before, ("list", "b", "password-2"), ("reached", "b", "password-2"), ("order", 0))[-1],
            "b:password-2:3 no turns",
        )

    def test_a_list_counts_only_under_its_own_record(self) -> None:
        self.assertEqual(self.device(("record", 7, 42, 2, 7)), ["counts"])
        self.assertEqual(self.device(("record", 7, 42, 2, 8)), ["forgotten"])
        self.assertEqual(self.device(("record", 7, 0, 2, 7)), ["forgotten"])
        self.assertEqual(self.device(("record", 7, 42, 21, 7)), ["forgotten"])


class TypedTest(DeviceTest):
    def test_one_that_works_is_kept_beside_the_others(self) -> None:
        answers = self.device(
            ("compiled", "image", "password"), ("typed", "a", "password"), ("typed", "a", "password"), ("order", 0)
        )
        self.assertEqual(answers, ["changed", "same", "a:password:3 image:password:0 no turns"])

    def test_one_that_does_not_connect_has_30_seconds(self) -> None:
        self.assertEqual(
            self.device(
                ("trial", "a", "password", 1000),
                ("trial", "a", "password", 30999),
                ("trial", "a", "password", 31000),
                ("trial", "b", "password", 32000),
                ("trial", "b", "password", 61999),
                ("trial", "b", "password", 62000),
            ),
            ["trying", "trying", "over", "trying", "trying", "over"],
        )

    def test_one_joined_after_its_time_is_kept_too(self) -> None:
        self.assertEqual(
            self.device(("compiled", "image", "password"), ("joined", "late", "password"), ("order", 0))[-1],
            "late:password:3 image:password:0 no turns",
        )

    def test_a_known_network_becomes_current_only_when_it_reaches_the_platform(self) -> None:
        answers = self.device(
            ("list", "a", "password", "b", "password"),
            ("reached", "a", "password"),
            ("joined", "b", "password"),
            ("order", 0),
            ("reached", "b", "password"),
            ("order", 0),
        )
        self.assertEqual(answers[2:4], ["same", "a:password:3 b:password:2 no turns"])
        self.assertEqual(answers[4:], ["changed", "b:password:3 a:password:2 no turns"])

    def test_the_eleventh_drops_the_one_unused_for_longest(self) -> None:
        typed = [("typed", f"n{i}", "password") for i in range(10)]
        order = self.device(*typed, ("reached", "n0", "password"), ("typed", "n10", "password"), ("order", 0))[-1]
        names = [item.split(":")[0] for item in order.split()[:-2]]
        self.assertEqual(names, ["n10", "n0", "n9", "n8", "n7", "n6", "n5", "n4", "n3", "n2"])

    def test_a_new_password_takes_the_place_of_the_old_one(self) -> None:
        self.assertEqual(
            self.device(("typed", "a", "password-1"), ("typed", "b", "password"), ("typed", "a", "password-2"), ("order", 0))[-1],
            "a:password-2:3 b:password:1 no turns",
        )

    def test_the_name_of_a_saved_one_leaves_the_saved_one_there(self) -> None:
        self.assertEqual(
            self.device(("list", "a", "password-1"), ("typed", "a", "password-2"), ("order", 0))[-1],
            "a:password-2:3 a:password-1:2 turns",
        )


class ChangeTest(DeviceTest):
    def test_each_result(self) -> None:
        start = ("ask", 7, "possible", 1000)
        for steps, last in (
            ([("step", 5000, "joined"), ("step", 9000, "joined", "reconnected")], "idle 71"),
            ([("step", 30999), ("step", 31000)], "idle 72"),
            ([("step", 30000, "joined"), ("step", 89999, "joined"), ("step", 90000, "joined")], "idle 73"),
        ):
            answers = self.device(start, *steps)
            self.assertEqual(answers[0], "started 70")
            self.assertEqual(set(answers[1:-1]), {"running 70"})
            self.assertEqual(answers[-1], last)
        self.assertEqual(self.device(("ask", 7, "impossible", 1000)), ["refused 74"])

    def test_a_connection_from_before_counts_only_after_it_survived(self) -> None:
        self.assertEqual(
            self.device(
                ("ask", 7, "possible", 0),
                ("step", 1000, "joined", "online"),
                ("step", 45999, "joined", "online"),
                ("step", 46000, "joined", "online"),
            )[1:],
            ["running 70", "running 70", "idle 71"],
        )

    def test_the_network_lost_again_before_the_platform(self) -> None:
        self.assertEqual(
            self.device(("ask", 7, "possible", 0), ("step", 1000, "joined"), ("step", 61000))[-1], "idle 73"
        )

    def test_the_same_or_a_lower_number_is_not_executed_again(self) -> None:
        self.assertEqual(
            self.device(
                ("ask", 7, "possible", 0),
                ("ask", 7, "possible", 10),
                ("step", 30000),
                ("ask", 7, "possible", 40000),
                ("ask", 6, "possible", 40000),
                ("ask", 8, "possible", 40000),
            )[1:],
            ["repeated 70", "idle 72", "repeated 72", "repeated 72", "started 80"],
        )

    def test_a_new_number_during_a_change_is_refused_and_the_change_goes_on(self) -> None:
        self.assertEqual(
            self.device(
                ("ask", 7, "possible", 0),
                ("ask", 8, "possible", 10),
                ("step", 1000, "joined"),
                ("step", 2000, "joined", "reconnected"),
                ("ask", 9, "possible", 3000),
            )[1:],
            ["refused 84", "running 84", "idle 84", "started 90"],
        )

    def test_a_restart_in_the_middle_did_not_connect(self) -> None:
        self.assertEqual(
            self.device(("restore", 7, 0), ("ask", 7, "possible", 0), ("ask", 8, "possible", 0)),
            ["interrupted 72", "repeated 72", "started 80"],
        )
        self.assertEqual(self.device(("restore", 7, 1)), ["known 71"])
        self.assertEqual(self.device(("restore", 0, 0)), ["known 0"])

    def test_numbers_the_platform_never_gives(self) -> None:
        self.assertEqual(
            self.device(("ask", 0, "possible", 0), ("ask", 1000001, "possible", 0), ("ask", 1000000, "possible", 0)),
            ["ignored 0", "ignored 0", "started 10000000"],
        )

    def test_the_clock_starting_again(self) -> None:
        self.assertEqual(
            self.device(("ask", 7, "possible", 2**32 - 1000), ("step", 28999), ("step", 29000))[1:],
            ["running 70", "idle 72"],
        )

    def test_a_second_change_to_the_same_name_with_another_password(self) -> None:
        self.assertEqual(
            self.device(
                ("list", "a", "password-1"),
                ("reached", "a", "password-1"),
                ("ask", 7, "possible", 0),
                ("step", 30000),
                ("ask", 8, "possible", 40000),
                ("step", 41000, "joined", "reconnected"),
                ("typed", "a", "password-2"),
                ("order", 0),
            )[3:],
            ["idle 72", "started 80", "idle 81", "changed", "a:password-2:3 a:password-1:2 turns"],
        )


if __name__ == "__main__":
    unittest.main()
