"""Assemble a checked, non-overwriting F411 + ESP32 release bundle. Never flashes devices."""
from __future__ import annotations
import argparse
import hashlib
import json
from pathlib import Path
import re
import tempfile
from datetime import datetime, timezone
from cryptography.hazmat.primitives import serialization
from cryptography.hazmat.primitives.asymmetric import ec
from firmware_tool import build_version, package, inspect, metadata, HEADER_BYTES


def sha256(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest()


def public_bytes(key) -> bytes:
    if not isinstance(key, ec.EllipticCurvePublicKey) or not isinstance(key.curve, ec.SECP256R1):
        raise ValueError("public key must be ECDSA P-256")
    return key.public_bytes(serialization.Encoding.X962, serialization.PublicFormat.UncompressedPoint)[1:]


def header_bytes(path: Path) -> bytes:
    text = path.read_text(encoding="utf-8-sig")
    text = re.sub(r"/\*.*?\*/|//[^\n]*", "", text, flags=re.S)
    match = re.search(r"\bOTA_TRUSTED_PUBLIC_KEY\s*\[\s*64\s*\]\s*=\s*\{([^}]*)\}", text)
    if not match:
        raise ValueError(f"cannot parse public key header: {path.name}")
    values = [int(v.strip().rstrip("uUlL"), 0) for v in match[1].split(",") if v.strip()]
    if len(values) > 64 or any(v < 0 or v > 255 for v in values):
        raise ValueError("invalid public key array")
    data = bytes(values + [0] * (64 - len(values)))
    if not any(data):
        raise ValueError("placeholder all-zero public key cannot be released")
    return data


def cache_values(path: Path) -> dict:
    result = {}
    for line in path.read_text(encoding="utf-8-sig").splitlines():
        match = re.match(r"([^#/:][^:]*):[^=]+=(.*)$", line)
        if match:
            result[match[1]] = match[2]
    return result


def config_values(path: Path) -> dict:
    result = {}
    for line in path.read_text(encoding="utf-8-sig").splitlines():
        if line.startswith("CONFIG_") and "=" in line:
            name, value = line.split("=", 1)
            result[name] = json.loads(value) if value.startswith('"') else value
    return result


def selected_header(value: str, project: Path, fallback: Path) -> Path:
    if not value:
        return fallback
    path = Path(value)
    return path if path.is_absolute() else project / path


def preflight(app_build: Path, boot_build: Path, gateway_build: Path,
              private_path: Path, public_path: Path, development=False) -> tuple[dict, dict[str, bytes]]:
    repo = Path(__file__).resolve().parent.parent
    app_build, boot_build, gateway_build = (p.resolve() for p in (app_build, boot_build, gateway_build))
    image_path = app_build / "SmartParking.bin"
    if not (app_build / "firmware_build.json").is_file():
        raise ValueError("application lacks post-build identity; rebuild with the current CMake target")
    version = build_version(image_path)
    private = serialization.load_pem_private_key(private_path.read_bytes(), password=None)
    if not isinstance(private, ec.EllipticCurvePrivateKey) or not isinstance(private.curve, ec.SECP256R1):
        raise ValueError("private key must be ECDSA P-256")
    public = serialization.load_pem_public_key(public_path.read_bytes())
    point = public_bytes(public)
    if public_bytes(private.public_key()) != point:
        raise ValueError("release private/public keys do not match")

    boot_cache = cache_values(boot_build / "CMakeCache.txt")
    boot_root = Path(boot_cache["CMAKE_HOME_DIRECTORY"])
    boot_header = selected_header(boot_cache.get("OTA_PUBLIC_KEY_HEADER", ""), boot_root, repo / "common/ota_public_key.h")
    gateway_cache = cache_values(gateway_build / "CMakeCache.txt")
    gateway_root = Path(gateway_cache["CMAKE_HOME_DIRECTORY"])
    config_path = Path(gateway_cache.get("SDKCONFIG", "sdkconfig"))
    if not config_path.is_absolute():
        config_path = gateway_root / config_path
    config = config_values(config_path)
    gateway_header = selected_header(config.get("CONFIG_PARKING_OTA_PUBLIC_KEY_HEADER", ""), gateway_root, repo / "common/ota_public_key.h")
    if header_bytes(boot_header) != point or header_bytes(gateway_header) != point:
        raise ValueError("Bootloader and gateway public keys must match the release key")

    # Also bind this check to the actual binaries, rather than trusting a newer config/header.
    boot = (boot_build / "ParkingBootloader.bin").read_bytes()
    gateway = (gateway_build / "parking_gateway.bin").read_bytes()
    if point not in boot or point not in gateway:
        raise ValueError("compiled binaries do not contain the selected release key; rebuild both targets")
    if not boot or len(boot) > 0x8000 or len(gateway) > 0x200000:
        raise ValueError("firmware exceeds its supported flash region")
    for flag in ("CONFIG_PARKING_ENABLE_COMMANDS", "CONFIG_PARKING_ENABLE_OTA"):
        if config.get(flag) != "y":
            raise ValueError("upgrade bundle requires gateway commands and OTA to be enabled")
    app_cache = cache_values(app_build / "CMakeCache.txt")
    if (app_cache.get("APP_ENABLE_OTA") != "ON" or app_cache.get("APP_ENABLE_GATEWAY") != "ON" or
            app_cache.get("APP_ENABLE_GSM") != "OFF"):
        raise ValueError("release application must enable gateway/OTA and disable GSM")
    if not development:
        if config.get("CONFIG_PARKING_RELEASE_BUILD") != "y":
            raise ValueError("build the gateway with release configuration checks, or use --development for test bundles")
        from urllib.parse import urlsplit
        if not config.get("CONFIG_PARKING_WIFI_SSID"):
            raise ValueError("release bundle requires a hotspot SSID")
        for field, scheme in (("CONFIG_PARKING_MQTT_URI", "mqtts"), ("CONFIG_PARKING_OTA_URL", "https")):
            uri = urlsplit(config.get(field, ""))
            host = (uri.hostname or "").lower().rstrip(".")
            if uri.scheme != scheme or not host or uri.username or uri.password:
                raise ValueError("release endpoints require TLS, a hostname and separate credentials")
            if host.endswith((".invalid", ".example", ".test")) or any(host == h or host.endswith("." + h) for h in ("example.com", "example.org", "example.net")):
                raise ValueError("release endpoints cannot use example/test hostnames")

    data = package(image_path.read_bytes(), private, version)
    info = inspect(data, public)
    files = {"f411.pkg": data, "bootloader_08000000.bin": boot,
             "application_08010000.bin": data[HEADER_BYTES:], "metadata_08008000.bin": metadata(data[:HEADER_BYTES]),
             "release_public.pem": public_path.read_bytes()}
    flash = json.loads((gateway_build / "flasher_args.json").read_text())
    esp_flash = []
    for address, relative in flash["flash_files"].items():
        if not re.fullmatch(r"0x[0-9a-fA-F]+", address):
            raise ValueError("invalid ESP32 flash address")
        source = (gateway_build / relative).resolve()
        if not source.is_relative_to(gateway_build):
            raise ValueError("ESP32 flash artifact points outside its build directory")
        name = f"esp32/{address}_{source.name}"
        files[name] = source.read_bytes()
        esp_flash.append({"address": address, "file": name})
    if not any(files[item["file"]] == gateway and int(item["address"], 16) == 0x10000 for item in esp_flash):
        raise ValueError("ESP32 flash arguments do not reference the checked gateway at 0x10000")
    manifest = {"schema": 1, "profile": "development" if development else "release",
                "created_utc": datetime.now(timezone.utc).isoformat(), "firmware": info,
                "public_key_sha256": sha256(point),
                "stm32_flash": [{"address": "0x08000000", "file": "bootloader_08000000.bin"},
                                {"address": "0x08010000", "file": "application_08010000.bin"},
                                {"address": "0x08008000", "file": "metadata_08008000.bin"}],
                "stm32_preserve_sectors": [6, 7], "stm32_erase_metadata_b": "0x0800C000",
                "esp32_flash": esp_flash,
                "files": {name: {"sha256": sha256(content), "bytes": len(content)} for name, content in files.items()}}
    return manifest, files


def assemble(output: Path, manifest: dict, files: dict[str, bytes]):
    output = output.resolve()
    if output.exists():
        raise FileExistsError("release output already exists; choose a new versioned directory")
    output.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix=".release-staging-", dir=output.parent) as temporary:
        staging = Path(temporary) / "bundle"
        staging.mkdir()
        for name, content in files.items():
            path = staging / name
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_bytes(content)
        (staging / "manifest.json").write_text(json.dumps(manifest, indent=2) + "\n", encoding="utf-8")
        (staging / "README.txt").write_text(
            "Profile: " + manifest["profile"] + "\n"
            "Use manifest.json for flash addresses and SHA-256 checks. Private keys are never included.\n"
            "Back up parking journals; preserve STM32 sectors 6/7. Metadata B must be erased on first provisioning.\n"
            "Initial metadata retains maintenance hold; explicitly release and rehome locally after confirmation.\n"
            "This bundle has not been flashed or validated on hardware.\n", encoding="utf-8")
        staging.rename(output)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("app-build", "boot-build", "gateway-build", "private", "public", "output-dir"):
        parser.add_argument("--" + name, type=Path, required=True)
    parser.add_argument("--development", action="store_true", help="allow test network profiles; explicitly mark the output as development")
    args = parser.parse_args()
    manifest, files = preflight(args.app_build, args.boot_build, args.gateway_build, args.private, args.public, args.development)
    assemble(args.output_dir, manifest, files)
    print(json.dumps({"output": str(args.output_dir.resolve()), "profile": manifest["profile"],
                      "version": manifest["firmware"]["version"], "files": len(files)}, indent=2))


if __name__ == "__main__":
    main()
