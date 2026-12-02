"""Generate ephemeral signed test vectors; no release private keys are stored."""
import importlib.util
from pathlib import Path
import struct
import sys
import zlib
from cryptography.hazmat.primitives import hashes
from cryptography.hazmat.primitives.asymmetric import ec, utils

root = Path(__file__).resolve().parents[2]
spec = importlib.util.spec_from_file_location("firmware_tool", root / "tools/firmware_tool.py")
tool = importlib.util.module_from_spec(spec)
spec.loader.exec_module(tool)
output = Path(__file__).parent / "build"
output.mkdir(exist_ok=True)
key = ec.generate_private_key(ec.SECP256R1())
payload = bytearray((i * 17 + 3) % 256 for i in range(1025))
struct.pack_into("<II", payload, 0, 0x20020000, tool.APP_ADDRESS + 17)
data = tool.package(bytes(payload), key, 0x10801)
(output / "ota_test_public.h").write_text(tool.public_header(key.public_key()), encoding="utf-8")
(output / "ota_good.pkg").write_bytes(data)
def signed_header_change(offset, value, name):
    changed = bytearray(data)
    struct.pack_into("<I", changed, offset, value)
    r, s = utils.decode_dss_signature(key.sign(bytes(changed[:64]), ec.ECDSA(hashes.SHA256())))
    changed[64:128] = r.to_bytes(32, "big") + s.to_bytes(32, "big")
    struct.pack_into("<I", changed, 128, zlib.crc32(changed[:128]))
    (output / name).write_bytes(changed)
signed_header_change(8, 0x1234, "ota_wrong_target.pkg")
signed_header_change(20, tool.APP_BYTES + 1, "ota_oversize.pkg")
signed_header_change(32, 0x1234, "ota_wrong_hash.pkg")
wrong_sig = bytearray(data)
wrong_sig[64] ^= 1
struct.pack_into("<I", wrong_sig, 128, zlib.crc32(wrong_sig[:128]))
(output / "ota_bad_signature.pkg").write_bytes(wrong_sig)
wrong_vector = bytearray(payload)
struct.pack_into("<I", wrong_vector, 0, 0x1000)
changed = bytearray(data[:132] + wrong_vector)
struct.pack_into("<I", changed, 28, zlib.crc32(wrong_vector))
import hashlib
changed[32:64] = hashlib.sha256(wrong_vector).digest()
r, s = utils.decode_dss_signature(key.sign(bytes(changed[:64]), ec.ECDSA(hashes.SHA256())))
changed[64:128] = r.to_bytes(32, "big") + s.to_bytes(32, "big")
struct.pack_into("<I", changed, 128, zlib.crc32(changed[:128]))
(output / "ota_bad_vector.pkg").write_bytes(changed)
assert tool.inspect(data, key.public_key())["signature_verified"]
parser = tool.Frames()
wire = tool.frame(16, 42, 99, bytes(8))
assert list(parser.feed(wire[:7])) == []
assert list(parser.feed(wire[7:])) == [(16, 42, 99, bytes(8))]
assert tool.response(data, 18, struct.pack("<II", 0, 128))[1][4:] == payload[:128]
assert tool.response(data, 18, struct.pack("<II", 1025, 1)) is None
assert tool.crc16(b"123456789") == 0x29B1
assert len(tool.metadata(data[:132])) == 192
try:
    tool.inspect(bytes(wrong_sig), key.public_key())
except Exception:
    pass
else:
    raise AssertionError("tampered signature was accepted")
print("PASS Python signing, inspection, metadata generation, UART framing and bounded block response")
