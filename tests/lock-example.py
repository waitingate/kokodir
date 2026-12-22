# The form's worked example (docs/SPEC.md 5.12) made again without Monocypher: Argon2id, ChaCha20 and Poly1305 by
# OpenSSL (3.2 or newer), BLAKE2b by Python. Run at each new Monocypher (SPEC 7.5): python tests\lock-example.py
# [path of openssl.exe]. Prints EQUAL. With another text after the path, prints that text's letters only.
import base64, hashlib, struct, subprocess, sys

openssl = sys.argv[1] if len(sys.argv) > 1 else "openssl"
password, salt = b"correct horse battery staple", bytes(range(16))
text = sys.argv[2].encode() if len(sys.argv) > 2 else b"Sunflower88"
example = "lock:AQABAgMEBQYHCAkKCwwNDg-Lo83dmAra6misEcMAtYnP4onf6NGvXdyXcpP3jp4rTiWyKg"


def run(args, data=b""):
    return subprocess.run([openssl] + args, input=data, capture_output=True, check=True).stdout


def chacha20(key, count_and_nonce, data):   # OpenSSL's IV is the block's count, 4 bytes, then the 12-byte nonce
    return run(["enc", "-chacha20", "-K", key.hex(), "-iv", count_and_nonce.hex()], data)


# The key: Argon2id 1.3, 19,456 KiB, 2 passes, 1 lane, 64 bytes.
key = run(["kdf", "-binary", "-keylen", "64", "-kdfopt", "pass:" + password.decode(), "-kdfopt", "hexsalt:" + salt.hex(),
           "-kdfopt", "iter:2", "-kdfopt", "memcost:19456", "-kdfopt", "lanes:1", "ARGON2ID"])
# The text's own number: BLAKE2b with the key's second half as its key, 8 bytes. XChaCha20's nonce is that and 16
# zero bytes.
number = hashlib.blake2b(text, key=key[32:], digest_size=8).digest()
wide = number + bytes(16)
# XChaCha20's subkey, HChaCha20 of the nonce's first 16 bytes. A ChaCha20 block is the rounds' result plus the block's
# start, so the result is the block minus the start; the subkey is its words 0 to 3 and 12 to 15.
block = struct.unpack("<16I", chacha20(key[:32], wide[:16], bytes(64)))
start = struct.unpack("<4I", b"expand 32-byte k") + struct.unpack("<4I", wide[:16])
subkey = struct.pack("<8I", *[(block[i] - s) & 0xFFFFFFFF for i, s in zip([0, 1, 2, 3, 12, 13, 14, 15], start)])
# ChaCha20-Poly1305 (RFC 8439) with the subkey and, as its nonce, 4 zero bytes and the wide nonce's last 8.
nonce = bytes(4) + wide[16:]
poly_key = chacha20(subkey, bytes(4) + nonce, bytes(32))
locked = chacha20(subkey, struct.pack("<I", 1) + nonce, text)
along = b"\x01" + salt   # checked along: the form's number and the start value


def padded(b):
    return b + bytes(-len(b) % 16)


checked = padded(along) + padded(locked) + struct.pack("<QQ", len(along), len(locked))
check = bytes.fromhex(run(["mac", "-macopt", "hexkey:" + poly_key.hex(), "POLY1305"], checked).decode().strip())
# The letters: base64 with - and _ (RFC 4648, section 5), no = at the end.
made = "lock:" + base64.urlsafe_b64encode(along + number + locked + check).rstrip(b"=").decode()
print(made)
if len(sys.argv) < 3:
    print("EQUAL" if made == example else "DIFFERENT from\n" + example)
    sys.exit(made != example)
