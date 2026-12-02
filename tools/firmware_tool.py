"""Signed F411 package creation, inspection, provisioning and UART recovery server."""
from __future__ import annotations
import argparse
import hashlib
import json
from pathlib import Path
import struct
import time
import zlib
from cryptography.hazmat.primitives import hashes, serialization
from cryptography.hazmat.primitives.asymmetric import ec, utils

APP_ADDRESS = 0x08010000
APP_BYTES = 0x30000
HEADER_BYTES = 132
PRODUCT = 0x53504634
MAGIC = 0x34465053
WIRE_VERSION = 3

def public_header(key) -> str:
    point = key.public_bytes(serialization.Encoding.X962, serialization.PublicFormat.UncompressedPoint)[1:]
    values = ",".join(f"0x{v:02x}" for v in point)
    return f"#ifndef OTA_PUBLIC_KEY_H\n#define OTA_PUBLIC_KEY_H\nstatic const unsigned char OTA_TRUSTED_PUBLIC_KEY[64] = {{{values}}};\n#endif\n"

def package(image: bytes, private_key, version: int) -> bytes:
    if not 8 <= len(image) <= APP_BYTES or not 0 < version <= 0xFFFFFFFF:
        raise ValueError("image size/version outside supported range")
    stack, reset = struct.unpack_from("<II", image)
    if not (0x20000000 < stack <= 0x20020000 and stack % 8 == 0 and reset & 1 and
            APP_ADDRESS <= reset & ~1 < APP_ADDRESS + len(image)):
        raise ValueError("invalid vectors; build the application for 0x08010000")
    prefix = struct.pack("<IHH6I", MAGIC, 1, HEADER_BYTES, PRODUCT, 1, version, len(image), APP_ADDRESS, zlib.crc32(image))
    prefix += hashlib.sha256(image).digest()
    signature = private_key.sign(prefix, ec.ECDSA(hashes.SHA256()))
    r, s = utils.decode_dss_signature(signature)
    header = prefix + r.to_bytes(32, "big") + s.to_bytes(32, "big")
    return header + struct.pack("<I", zlib.crc32(header)) + image

def inspect(data: bytes, key=None) -> dict:
    if len(data) < HEADER_BYTES:
        raise ValueError("truncated package")
    magic, fmt, header_size, product, hardware, version, size, address, crc = struct.unpack_from("<IHH6I", data)
    if (magic, fmt, header_size, product, hardware, address) != (MAGIC, 1, HEADER_BYTES, PRODUCT, 1, APP_ADDRESS):
        raise ValueError("unsupported package header/target")
    if not 8 <= size <= APP_BYTES or len(data) != HEADER_BYTES + size or not version:
        raise ValueError("invalid package size/version")
    if zlib.crc32(data[:128]) != struct.unpack_from("<I", data, 128)[0]:
        raise ValueError("header CRC mismatch")
    image = data[HEADER_BYTES:]
    if zlib.crc32(image) != crc or hashlib.sha256(image).digest() != data[32:64]:
        raise ValueError("image CRC/SHA mismatch")
    stack, reset = struct.unpack_from("<II", image)
    if not (0x20000000 < stack <= 0x20020000 and not stack & 7 and reset & 1 and address <= reset & ~1 < address + size):
        raise ValueError("invalid application vectors")
    if key:
        r, s = int.from_bytes(data[64:96], "big"), int.from_bytes(data[96:128], "big")
        key.verify(utils.encode_dss_signature(r, s), data[:64], ec.ECDSA(hashes.SHA256()))
    return dict(version=version, size=size, address=hex(address), sha256=data[32:64].hex(), signature_verified=bool(key))

def metadata(header: bytes) -> bytes:
    record = bytearray(b"\xff" * 192)
    struct.pack_into("<5I", record, 0, 0x3241544F, 1, 1, 1, 0)
    record[20:32] = bytes(12)
    record[32:164] = header
    struct.pack_into("<II", record, 164, zlib.crc32(record[:164]), 0x434F4D54)
    return bytes(record)

def crc16(data: bytes) -> int:
    value = 0xFFFF
    for byte in data:
        value ^= byte << 8
        for _ in range(8):
            value = ((value << 1) ^ (0x1021 if value & 0x8000 else 0)) & 0xFFFF
    return value

def frame(kind: int, sequence: int, session: int, payload=b"") -> bytes:
    body = struct.pack("<BBHII", WIRE_VERSION, kind, len(payload), sequence, session) + payload
    return b"\xa5\x5a" + body + struct.pack("<H", crc16(body))

class Frames:
    def __init__(self):
        self.buffer = bytearray()
    def feed(self, data: bytes):
        self.buffer.extend(data)
        while len(self.buffer) >= 6:
            if self.buffer[:2] != b"\xa5\x5a":
                del self.buffer[0]
                continue
            version, kind, length = struct.unpack_from("<BBH", self.buffer, 2)
            if version != WIRE_VERSION or length > 160:
                del self.buffer[0]
                continue
            total = length + 16
            if len(self.buffer) < total:
                return
            packet = bytes(self.buffer[:total])
            if crc16(packet[2:-2]) != struct.unpack_from("<H", packet, total - 2)[0]:
                del self.buffer[0]
                continue
            del self.buffer[:total]
            sequence, session = struct.unpack_from("<II", packet, 6)
            yield kind, sequence, session, packet[14:-2]

def response(package_data: bytes, kind: int, payload: bytes):
    if kind == 16 and len(payload) == 8:
        return 17, package_data[:HEADER_BYTES]
    if kind == 18 and len(payload) == 8:
        offset, count = struct.unpack("<II", payload)
        image = package_data[HEADER_BYTES:]
        if 0 < count <= 128 and offset <= len(image) and count <= len(image) - offset:
            return 19, struct.pack("<I", offset) + image[offset:offset + count]
    return None

def serve(path: Path, port: str, key, baud: int):
    import serial
    data = path.read_bytes()
    print(inspect(data, key))
    parser = Frames()
    print("Recovery responder ready. Hold PA0/KEY while resetting F411, or request OTA installation.")
    with serial.Serial(port, baud, timeout=0.05, write_timeout=1) as uart:
        last_log = 0.0
        while True:
            for kind, sequence, session, payload in parser.feed(uart.read(256)):
                reply = response(data, kind, payload)
                if reply:
                    uart.write(frame(reply[0], sequence, session, reply[1]))
                elif kind in (21, 22) and len(payload) == 24 and time.monotonic() - last_log > 0.25:
                    print(dict(zip(("phase", "error", "offset", "total", "version", "metadata_state"), struct.unpack("<6I", payload))))
                    last_log = time.monotonic()

def write_new(path: Path, data: bytes, force=False):
    path.parent.mkdir(parents=True, exist_ok=True)
    with path.open("wb" if force else "xb") as file:
        file.write(data)


def build_version(image: Path, requested=None, version_file: Path | None = None) -> int:
    """Read build metadata when present; retain explicit versions for raw test images."""
    source = version_file or image.with_name("firmware_version.txt")
    version = int(source.read_text().strip(), 0) if source.exists() else requested
    if version_file is not None and not source.exists():
        raise ValueError("specified build version file does not exist")
    if version is None or not 0 < version <= 0xFFFFFFFF:
        raise ValueError("provide a build version file or --version")
    if requested is not None and requested != version:
        raise ValueError("package version differs from the application build")
    identity_path = image.with_name("firmware_build.json")
    if identity_path.exists():
        identity = json.loads(identity_path.read_text())
        if (identity.get("schema") != 1 or int(identity["version"], 0) != version or
                identity.get("image_sha256") != hashlib.sha256(image.read_bytes()).hexdigest()):
            raise ValueError("application build identity does not match this image/version; rebuild first")
    return version

def main():
    parser = argparse.ArgumentParser(description=__doc__)
    sub = parser.add_subparsers(dest="command", required=True)
    keygen = sub.add_parser("keygen")
    keygen.add_argument("--private", type=Path, required=True)
    keygen.add_argument("--public", type=Path, required=True)
    keygen.add_argument("--public-header", type=Path)
    keygen.add_argument("--force", action="store_true")
    pack = sub.add_parser("pack")
    pack.add_argument("--image", type=Path, required=True)
    pack.add_argument("--private", type=Path, required=True)
    pack.add_argument("--version", type=lambda s: int(s, 0))
    pack.add_argument("--version-file", type=Path)
    pack.add_argument("--output", type=Path, required=True)
    pack.add_argument("--force", action="store_true")
    for name in ("inspect", "serve", "factory"):
        command = sub.add_parser(name)
        command.add_argument("package", type=Path)
        command.add_argument("--public", type=Path, required=True)
        if name == "serve":
            command.add_argument("--port", required=True)
            command.add_argument("--baud", type=int, default=115200)
        if name == "factory":
            command.add_argument("--output-dir", type=Path, required=True)
    args = parser.parse_args()
    if args.command == "keygen":
        key = ec.generate_private_key(ec.SECP256R1())
        write_new(args.private, key.private_bytes(serialization.Encoding.PEM, serialization.PrivateFormat.PKCS8, serialization.NoEncryption()), args.force)
        write_new(args.public, key.public_key().public_bytes(serialization.Encoding.PEM, serialization.PublicFormat.SubjectPublicKeyInfo), args.force)
        if args.public_header:
            write_new(args.public_header, public_header(key.public_key()).encode(), args.force)
    elif args.command == "pack":
        key = serialization.load_pem_private_key(args.private.read_bytes(), password=None)
        if not isinstance(key.curve, ec.SECP256R1):
            raise ValueError("release key must be ECDSA P-256")
        version = build_version(args.image, args.version, args.version_file)
        data = package(args.image.read_bytes(), key, version)
        write_new(args.output, data, args.force)
        print(inspect(data, key.public_key()))
    else:
        key = serialization.load_pem_public_key(args.public.read_bytes())
        data = args.package.read_bytes()
        print(inspect(data, key))
        if args.command == "serve":
            serve(args.package, args.port, key, args.baud)
        elif args.command == "factory":
            write_new(args.output_dir / "application_08010000.bin", data[HEADER_BYTES:])
            write_new(args.output_dir / "metadata_08008000.bin", metadata(data[:HEADER_BYTES]))
            print("Flash bootloader at 0x08000000, application at 0x08010000, metadata at 0x08008000. Do not mass erase parking journals.")

if __name__ == "__main__":
    main()
