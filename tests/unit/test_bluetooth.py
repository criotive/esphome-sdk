"""Unit tests for who may send a Wi-Fi over Bluetooth, and when it is on, on the firmware's own code."""

import functools
import hashlib
import hmac
import subprocess
import tempfile
import unittest
from pathlib import Path

_HERE = Path(__file__).resolve().parent
_COMPONENTS = _HERE.parent.parent / "components"
_PASSWORD = "kqm-xtrv-bwh"
_ITERATIONS = 10_000  # As the page calculates it.
# The salt the device starts with, as it counts up from zero.
_SALT = bytes(range(16))
_MINUTE = 60_000

_build = tempfile.TemporaryDirectory()
_CLI = Path(_build.name) / "bluetooth_cli"


def setUpModule() -> None:
    unittest.addModuleCleanup(_build.cleanup)
    # The path that ESPHome gives the components.
    (Path(_build.name) / "esphome").mkdir()
    (Path(_build.name) / "esphome" / "components").symlink_to(_COMPONENTS)
    subprocess.run(
        ["g++", "-std=c++20", "-Wall", "-Werror", "-D_GLIBCXX_ASSERTIONS", "-fsanitize=address,undefined"]
        + [f"-I{_build.name}", f"-I{_COMPONENTS / 'setup_bluetooth'}", _HERE / "bluetooth_cli.cpp", "-o", _CLI],
        check=True,
    )


@functools.cache
def key_of(password: str) -> bytes:
    return hashlib.pbkdf2_hmac("sha256", password.encode(), _SALT, _ITERATIONS)


def proof_of(password: str, challenge: str) -> bytes:
    message = b"criotive-wifi-setup-v1" + bytes.fromhex(challenge)
    return hmac.new(key_of(password), message, hashlib.sha256).digest()


def command(ssid: bytes, password: bytes, code: int = 1) -> bytes:
    data = bytes([len(ssid)]) + ssid + bytes([len(password)]) + password
    packet = bytes([code, len(data)]) + data
    return packet + bytes([sum(packet) & 0xFF])


class Device(unittest.TestCase):
    def setUp(self) -> None:
        self.cli = subprocess.Popen([_CLI], stdin=subprocess.PIPE, stdout=subprocess.PIPE, text=True, bufsize=1)
        self.challenge = ""

    def tearDown(self) -> None:
        self.cli.stdin.close()
        self.assertEqual(self.cli.wait(), 0)
        self.cli.stdout.close()

    def ask(self, *words: object) -> str:
        self.cli.stdin.write("\t".join(map(str, words)) + "\n")
        return self.cli.stdout.readline().rstrip("\n")

    def connect(self, connection: int = 0) -> None:
        self.challenge = self.ask("connect", connection)

    def proof(self, piece: bytes, connection: int = 0, now: int = 0, local: str = _PASSWORD) -> str:
        result, self.challenge = self.ask("proof", connection, now, piece.hex(), key_of(local).hex()).split(" ")
        return result

    def prove(self, password: str = _PASSWORD, connection: int = 0, now: int = 0) -> str:
        return self.proof(proof_of(password, self.challenge), connection, now)

    def send(self, packet: bytes = command(b"Main", b"password"), connection: int = 0, now: int = 0) -> str:
        return self.ask("wifi", connection, now, packet.hex())


class HmacTest(Device):
    def test_it_is_hmac_sha256_for_every_size_it_takes(self) -> None:
        for key_size in (1, 8, 12, 32, 63, 64):
            key = bytes((7 * i + 200) % 256 for i in range(key_size))
            for size in range(56):
                message = bytes((31 * i + key_size) % 256 for i in range(size))
                expected = hmac.new(key, message, hashlib.sha256).hexdigest()
                self.assertEqual(self.ask("hmac", key.hex(), message.hex()), expected, (key_size, size))


class KeyTest(Device):
    def test_it_is_pbkdf2_of_the_password_a_little_at_a_time(self) -> None:
        self.assertEqual(self.ask("key", _PASSWORD), _SALT.hex())
        self.assertEqual(self.ask("work", _ITERATIONS - 2), "working")
        self.assertEqual(self.ask("work", 100), key_of(_PASSWORD).hex())
        self.assertEqual(self.ask("work", 100), key_of(_PASSWORD).hex())

    def test_it_belongs_to_one_password(self) -> None:
        self.assertEqual(self.ask("key of", _PASSWORD), "no")
        self.ask("key", _PASSWORD)
        self.assertEqual(self.ask("key of", _PASSWORD), "yes")
        self.assertEqual(self.ask("key of", _PASSWORD + "x"), "no")

    def test_another_start_has_another_salt(self) -> None:
        self.assertNotEqual(self.ask("key", _PASSWORD), self.ask("key", _PASSWORD))


class ProofTest(Device):
    def test_the_vector_the_page_is_tested_with(self) -> None:
        self.connect()
        self.assertEqual(self.challenge, "000102030405060708090a0b0c0d0e0f")
        proof = bytes.fromhex("7371ac2e0908ae00fcef7307a33d3e497f583575fc314e4a2c959f0724ce46f6")
        self.assertEqual(proof_of(_PASSWORD, self.challenge), proof)
        self.assertEqual(self.proof(proof[:20]), "waiting")
        self.assertEqual(self.proof(proof[20:]), "accepted")

    def test_one_wrong_bit_is_refused(self) -> None:
        for place in (0, 15, 31):
            self.connect()
            proof = bytearray(proof_of(_PASSWORD, self.challenge))
            proof[place] ^= 0x80
            self.assertEqual(self.proof(bytes(proof)), "refused")
            self.assertEqual(self.send(), "not authorized")

    def test_a_proof_counts_once(self) -> None:
        self.connect()
        proof = proof_of(_PASSWORD, self.challenge)
        self.assertEqual(self.proof(proof), "accepted")
        self.assertEqual(self.proof(proof), "refused")
        self.connect()
        self.assertEqual(self.proof(proof), "refused")

    def test_a_proof_too_long_is_refused_and_leaves_nothing(self) -> None:
        self.connect()
        self.assertEqual(self.proof(proof_of(_PASSWORD, self.challenge) + b"x"), "refused")
        self.assertEqual(self.prove(), "accepted")

    def test_pieces_of_two_connections_do_not_add_up(self) -> None:
        self.connect(0)
        self.connect(1)
        proof = proof_of(_PASSWORD, self.challenge)
        self.assertEqual(self.proof(proof[:20], connection=0), "waiting")
        self.assertEqual(self.proof(proof[20:], connection=1), "waiting")
        self.assertEqual(self.proof(proof[:20], connection=1), "refused")

    def test_pieces_end_with_their_connection(self) -> None:
        self.connect()
        self.proof(b"x" * 20)
        self.ask("disconnect", 0)
        self.connect()
        self.assertEqual(self.prove(), "accepted")

    def test_no_key_accepts_nothing(self) -> None:
        self.connect()
        self.assertTrue(self.ask("proof", 0, 0, proof_of("", self.challenge).hex()).startswith("refused"))
        self.assertEqual(self.send(), "not authorized")


class LockTest(Device):
    def refuse(self, times: int, now: int = 0) -> list[str]:
        return [self.prove("wrong", now=now) for _ in range(times)]

    def test_five_refusals_lock_for_a_minute(self) -> None:
        self.connect()
        self.assertEqual(self.refuse(5, now=1000), ["refused"] * 4 + ["locked"])
        self.assertEqual(self.prove(now=1000), "locked")
        self.assertEqual(self.send(now=1000), "not authorized")
        self.assertEqual(self.ask("locked", 1000 + _MINUTE - 1), "yes")
        self.assertEqual(self.prove(now=1000 + _MINUTE - 1), "locked")
        self.assertEqual(self.ask("locked", 1000 + _MINUTE), "no")
        self.assertEqual(self.prove(now=1000 + _MINUTE), "accepted")

    def test_the_lock_is_for_whoever_connects(self) -> None:
        self.connect(0)
        self.refuse(5)
        self.ask("disconnect", 0)
        self.connect(1)
        self.assertEqual(self.prove(connection=1), "locked")

    def test_a_new_connection_does_not_count_again(self) -> None:
        for connection in range(4):
            self.connect(connection)
            self.assertEqual(self.prove("wrong", connection), "refused")
        self.connect(4)
        self.assertEqual(self.prove("wrong", 4), "locked")

    def test_an_accepted_proof_counts_again_from_zero(self) -> None:
        self.connect()
        self.refuse(4)
        self.assertEqual(self.prove(), "accepted")
        self.assertEqual(self.refuse(5), ["refused"] * 4 + ["locked"])

    def test_after_the_lock_an_old_password_may_come_first(self) -> None:
        self.connect()
        self.refuse(5)
        self.assertEqual(self.prove("old", now=_MINUTE), "refused")
        self.assertEqual(self.prove(now=_MINUTE), "accepted")


class PermissionTest(Device):
    def test_a_wifi_without_a_proof(self) -> None:
        self.connect()
        self.assertEqual(self.send(), "not authorized")

    def test_a_wifi_after_a_proof(self) -> None:
        self.connect()
        self.prove()
        self.assertEqual(self.send(), "taken Main|password")

    def test_one_proof_is_for_one_wifi(self) -> None:
        # Whether it connected or not: nobody tells the permission.
        self.connect()
        self.prove()
        self.send()
        self.assertEqual(self.send(command(b"Other", b"password")), "not authorized")
        self.prove()
        self.assertEqual(self.send(command(b"Other", b"password")), "taken Other|password")

    def test_a_refused_proof_ends_the_permission_of_its_connection_only(self) -> None:
        self.connect(0)
        self.prove(connection=0)
        self.connect(1)
        self.prove("wrong", connection=1)
        self.assertEqual(self.send(connection=0), "taken Main|password")
        self.prove(connection=0)
        self.prove("wrong", connection=0)
        self.assertEqual(self.send(connection=0), "not authorized")

    def test_a_second_connection_gets_nothing_from_the_first(self) -> None:
        packet = command(b"Main", b"password")
        self.connect(0)
        self.prove(connection=0)
        self.connect(1)
        self.assertEqual(self.send(connection=1), "not authorized")
        self.assertEqual(self.send(packet[:9], connection=0), "incomplete")
        self.assertEqual(self.send(packet[9:], connection=1), "not authorized")
        self.assertEqual(self.send(packet[9:], connection=0), "taken Main|password")

    def test_connecting_again_within_the_time(self) -> None:
        self.connect(0)
        self.prove(connection=0, now=0)
        self.ask("disconnect", 0)
        self.assertEqual(self.send(connection=0, now=1), "not authorized")
        self.connect(0)
        self.assertEqual(self.send(connection=0, now=1), "not authorized")

    def test_a_reused_number_whose_end_was_missed(self) -> None:
        self.connect(0)
        self.prove(connection=0)
        self.connect(0)
        self.assertEqual(self.send(connection=0), "not authorized")

    def test_the_end_of_another_connection_takes_nothing_away(self) -> None:
        self.connect(0)
        self.prove(connection=0)
        self.connect(1)
        self.ask("disconnect", 1)
        self.assertEqual(self.send(connection=0), "taken Main|password")

    def test_pieces_already_sent_end_with_their_connection(self) -> None:
        packet = command(b"Main", b"password")
        self.connect(0)
        self.prove(connection=0)
        self.assertEqual(self.send(packet[:9], connection=0), "incomplete")
        self.ask("disconnect", 0)
        self.connect(1)
        self.assertEqual(self.send(packet[9:], connection=1), "not authorized")
        self.prove(connection=1)
        self.assertEqual(self.send(connection=1), "taken Main|password")

    def test_ten_seconds(self) -> None:
        packet = command(b"Main", b"password")
        self.connect()
        self.prove(now=5000)
        self.assertEqual(self.send(packet[:9], now=14_999), "incomplete")
        self.assertEqual(self.send(packet[9:], now=15_000), "not authorized")
        self.prove(now=20_000)
        self.assertEqual(self.send(now=29_999), "taken Main|password")

    def test_the_clock_may_start_again_from_zero(self) -> None:
        self.connect()
        self.prove(now=2**32 - 5000)
        self.assertEqual(self.send(now=4_999), "taken Main|password")
        self.prove(now=2**32 - 5000)
        self.assertEqual(self.send(now=5_000), "not authorized")


class CommandTest(Device):
    def send_proved(self, packet: bytes) -> str:
        self.connect()
        self.assertEqual(self.prove(), "accepted")
        answer = self.send(packet)
        self.assertEqual(self.send(), "incomplete" if answer == "incomplete" else "not authorized")
        return answer

    def test_the_longest_and_the_unusual(self) -> None:
        for ssid, password in (
            ("n" * 32, "p" * 63),
            ("Escape Provisório ☕", "senha com espaços "),
            ("Open", ""),
        ):
            self.assertEqual(self.send_proved(command(ssid.encode(), password.encode())), f"taken {ssid}|{password}")

    def test_byte_by_byte(self) -> None:
        self.connect()
        self.prove()
        *start, last = command(b"n" * 32, b"p" * 63)
        for byte in start:
            self.assertEqual(self.send(bytes([byte])), "incomplete")
        self.assertEqual(self.send(b""), "incomplete")
        self.assertEqual(self.send(bytes([last])), f"taken {'n' * 32}|{'p' * 63}")

    def test_what_is_not_a_wifi(self) -> None:
        right = command(b"Main", b"password")
        for packet in (
            right[:-1] + bytes([right[-1] ^ 1]),
            right + b"x",
            command(b"Main", b"password", code=2),
            command(b"", b"password"),
            command(b"n" * 33, b"password"),
            command(b"Main", b"short"),
            command(b"Main", b"p" * 64),
            command(b"Ma\nin", b"password"),
            bytes([1, 0, 1]),
            bytes([1, 1, 0, 2]),
            # Sizes that reach past what was sent.
            bytes([1, 2, 200, 0, 203]),
            bytes([1, 2, 0, 200, 203]),
            bytes([1, 3, 1, 65, 200, 14]),
            bytes([1, 254]) + b"x" * 200,
        ):
            self.assertEqual(self.send_proved(packet), "invalid", packet)


class PowerTest(Device):
    def test_without_a_network_it_is_on_from_the_start(self) -> None:
        self.ask("boot", 0, 0)
        self.assertEqual(self.ask("power", 0, 1, 1000), "on")

    def test_with_a_network_it_waits_thirty_seconds(self) -> None:
        self.ask("boot", 1, 1000)
        self.assertEqual(self.ask("power", 0, 1, 30_999), "off")
        self.assertEqual(self.ask("power", 0, 1, 31_000), "on")

    def test_it_ends_after_twelve_seconds_in_a_row(self) -> None:
        self.ask("boot", 0, 0)
        self.assertEqual(self.ask("power", 1, 1, 1000), "on")
        self.assertEqual(self.ask("power", 1, 1, 12_999), "on")
        self.assertEqual(self.ask("power", 0, 1, 13_000), "on")
        self.assertEqual(self.ask("power", 1, 1, 14_000), "on")
        self.assertEqual(self.ask("power", 1, 1, 25_999), "on")
        self.assertEqual(self.ask("power", 1, 1, 26_000), "off")

    def test_a_short_outage_does_not_turn_it_on(self) -> None:
        self.ask("boot", 1, 0)
        self.ask("power", 1, 1, 1000)
        self.assertEqual(self.ask("power", 0, 1, 20_000), "off")
        self.assertEqual(self.ask("power", 1, 1, 49_000), "off")
        self.assertEqual(self.ask("power", 0, 1, 50_000), "off")
        self.assertEqual(self.ask("power", 0, 1, 79_999), "off")
        self.assertEqual(self.ask("power", 0, 1, 80_000), "on")

    def test_never_without_a_local_password(self) -> None:
        self.ask("boot", 0, 0)
        self.assertEqual(self.ask("power", 0, 0, 100_000), "off")
        self.assertEqual(self.ask("power", 0, 1, 101_000), "on")
        self.assertEqual(self.ask("power", 0, 0, 102_000), "off")


if __name__ == "__main__":
    unittest.main()
