"""Release-tool tests with temporary keys and files; no device or real release key needed."""
import hashlib
import json
from pathlib import Path
import struct
import subprocess
import sys
import tempfile
import unittest
from cryptography.hazmat.primitives import serialization
from cryptography.hazmat.primitives.asymmetric import ec
from firmware_tool import public_header, build_version, inspect
from release_firmware import preflight, assemble, public_bytes, header_bytes


class ReleaseTests(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        self.root = Path(self.temp.name)
        self.app, self.boot, self.gateway = (self.root / name for name in ("app", "boot", "gateway"))
        for directory in (self.app, self.boot, self.gateway):
            directory.mkdir()
        self.key = ec.generate_private_key(ec.SECP256R1())
        self.private, self.public, self.header = (self.root / name for name in ("private.pem", "public.pem", "public.h"))
        self.private.write_bytes(self.key.private_bytes(serialization.Encoding.PEM, serialization.PrivateFormat.PKCS8, serialization.NoEncryption()))
        self.public.write_bytes(self.key.public_key().public_bytes(serialization.Encoding.PEM, serialization.PublicFormat.SubjectPublicKeyInfo))
        self.header.write_text(public_header(self.key.public_key()))
        self.image = self.app / "SmartParking.bin"
        self.image.write_bytes(struct.pack("<II", 0x20020000, 0x08010009) + bytes(range(64)))
        (self.app / "firmware_version.txt").write_text("0x10801\n")
        self.identity()
        (self.app / "CMakeCache.txt").write_text("APP_ENABLE_OTA:BOOL=ON\nAPP_ENABLE_GATEWAY:BOOL=ON\nAPP_ENABLE_GSM:BOOL=OFF\n")
        (self.boot / "CMakeCache.txt").write_text(f"CMAKE_HOME_DIRECTORY:INTERNAL={self.root.as_posix()}\nOTA_PUBLIC_KEY_HEADER:STRING={self.header.as_posix()}\n")
        (self.gateway / "CMakeCache.txt").write_text(f"CMAKE_HOME_DIRECTORY:INTERNAL={self.gateway.as_posix()}\nSDKCONFIG:STRING=sdkconfig\n")
        self.config = {
            "CONFIG_PARKING_OTA_PUBLIC_KEY_HEADER": self.header.as_posix(),
            "CONFIG_PARKING_ENABLE_COMMANDS": "y", "CONFIG_PARKING_ENABLE_OTA": "y",
            "CONFIG_PARKING_RELEASE_BUILD": "y", "CONFIG_PARKING_WIFI_SSID": "hotspot",
            "CONFIG_PARKING_MQTT_URI": "mqtts://broker.garage.local:8883",
            "CONFIG_PARKING_OTA_URL": "https://firmware.garage.local/f411.pkg",
        }
        self.write_config()
        point = public_bytes(self.key.public_key())
        (self.boot / "ParkingBootloader.bin").write_bytes(b"boot" + point)
        (self.gateway / "parking_gateway.bin").write_bytes(b"gateway" + point)
        (self.gateway / "bootloader.bin").write_bytes(b"ESP boot")
        (self.gateway / "partition-table.bin").write_bytes(b"partitions")
        (self.gateway / "flasher_args.json").write_text(json.dumps({"flash_files": {
            "0x0": "bootloader.bin", "0x8000": "partition-table.bin", "0x10000": "parking_gateway.bin"}}))

    def write_config(self):
        text = "\n".join(k + "=" + (v if v == "y" else json.dumps(v)) for k, v in self.config.items())
        (self.gateway / "sdkconfig").write_text(text)

    def identity(self):
        (self.app / "firmware_build.json").write_text(json.dumps({"schema": 1, "version": "0x10801", "image_sha256": hashlib.sha256(self.image.read_bytes()).hexdigest()}))

    def check(self, development=False):
        return preflight(self.app, self.boot, self.gateway, self.private, self.public, development)

    def test_automatic_version_and_explicit_mismatch(self):
        self.assertEqual(build_version(self.image), 0x10801)
        with self.assertRaises(ValueError): build_version(self.image, 0x10802)

    def test_tampered_image_and_stale_identity(self):
        self.image.write_bytes(self.image.read_bytes() + b"changed")
        with self.assertRaises(ValueError): self.check()

    def test_missing_build_identity(self):
        (self.app / "firmware_build.json").unlink()
        with self.assertRaises(ValueError): self.check()

    def test_wrong_public_key(self):
        other = ec.generate_private_key(ec.SECP256R1())
        self.public.write_bytes(other.public_key().public_bytes(serialization.Encoding.PEM, serialization.PublicFormat.SubjectPublicKeyInfo))
        with self.assertRaises(ValueError): self.check()

    def test_header_key_mismatch(self):
        self.header.write_text(public_header(ec.generate_private_key(ec.SECP256R1()).public_key()))
        with self.assertRaises(ValueError): self.check()

    def test_placeholder_key_rejected(self):
        self.header.write_text("static const unsigned char OTA_TRUSTED_PUBLIC_KEY[64] = {0};")
        with self.assertRaises(ValueError): header_bytes(self.header)

    def test_config_changed_without_rebuilding(self):
        (self.gateway / "parking_gateway.bin").write_bytes(b"stale gateway")
        with self.assertRaises(ValueError): self.check()

    def test_release_profile_and_development_label(self):
        self.config["CONFIG_PARKING_RELEASE_BUILD"] = "n"; self.write_config()
        with self.assertRaises(ValueError): self.check()
        manifest, _ = self.check(True)
        self.assertEqual(manifest["profile"], "development")

    def test_tls_and_reserved_hosts(self):
        for uri in ("mqtt://host:1883", "mqtts://broker.EXAMPLE.invalid.", "mqtts://host:secret@broker.local"):
            self.config["CONFIG_PARKING_MQTT_URI"] = uri; self.write_config()
            with self.assertRaises(ValueError): self.check()

    def test_disabled_features_and_oversized_boot(self):
        self.config["CONFIG_PARKING_ENABLE_OTA"] = "n"; self.write_config()
        with self.assertRaises(ValueError): self.check()
        self.config["CONFIG_PARKING_ENABLE_OTA"] = "y"; self.write_config()
        path = self.boot / "ParkingBootloader.bin"
        path.write_bytes(path.read_bytes() + bytes(0x8000))
        with self.assertRaises(ValueError): self.check()

    def test_flash_path_escape_rejected(self):
        (self.gateway / "flasher_args.json").write_text(json.dumps({"flash_files": {"0x0": "../private.pem"}}))
        with self.assertRaises(ValueError): self.check()

    def test_complete_bundle_hashes_signature_and_no_private_key(self):
        manifest, files = self.check()
        out = self.root / "release"
        assemble(out, manifest, files)
        for name, info in manifest["files"].items():
            self.assertEqual(hashlib.sha256((out / name).read_bytes()).hexdigest(), info["sha256"])
        self.assertTrue(inspect((out / "f411.pkg").read_bytes(), self.key.public_key())["signature_verified"])
        self.assertEqual(len(manifest["stm32_flash"]), 3)
        self.assertEqual(manifest["stm32_preserve_sectors"], [6, 7])
        self.assertFalse(any("PRIVATE KEY" in path.read_text(errors="ignore") for path in out.rglob("*") if path.is_file()))

    def test_existing_release_is_never_overwritten(self):
        manifest, files = self.check()
        out = self.root / "release"; out.mkdir(); (out / "keep").write_text("original")
        with self.assertRaises(FileExistsError): assemble(out, manifest, files)
        self.assertEqual((out / "keep").read_text(), "original")

    def test_legacy_raw_test_image_explicit_version(self):
        (self.app / "firmware_build.json").unlink(); (self.app / "firmware_version.txt").unlink()
        self.assertEqual(build_version(self.image, 7), 7)
        with self.assertRaises(ValueError): build_version(self.image)

    def test_pack_command_reads_version_and_rejects_mismatch(self):
        tool = Path(__file__).with_name("firmware_tool.py")
        output = self.root / "packed.pkg"
        command = [sys.executable, str(tool), "pack", "--image", str(self.image), "--private", str(self.private), "--output", str(output)]
        result = subprocess.run(command, capture_output=True, text=True)
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertEqual(inspect(output.read_bytes(), self.key.public_key())["version"], 0x10801)
        output.unlink()
        result = subprocess.run(command + ["--version", "0x10802"], capture_output=True, text=True)
        self.assertNotEqual(result.returncode, 0)
        self.assertFalse(output.exists())

    def test_release_command_creates_bundle_and_refuses_overwrite(self):
        tool = Path(__file__).with_name("release_firmware.py")
        output = self.root / "cli-release"
        command = [sys.executable, str(tool), "--app-build", str(self.app), "--boot-build", str(self.boot),
                   "--gateway-build", str(self.gateway), "--private", str(self.private), "--public", str(self.public), "--output-dir", str(output)]
        result = subprocess.run(command, capture_output=True, text=True)
        self.assertEqual(result.returncode, 0, result.stderr)
        original = (output / "manifest.json").read_bytes()
        result = subprocess.run(command, capture_output=True, text=True)
        self.assertNotEqual(result.returncode, 0)
        self.assertEqual(original, (output / "manifest.json").read_bytes())


if __name__ == "__main__":
    unittest.main(verbosity=2)
