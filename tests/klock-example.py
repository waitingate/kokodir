# A .klock file (docs/SPEC.md 5.14) made and opened without Kokodir's code and without Monocypher: Argon2id, ChaCha20
# and Poly1305 by OpenSSL (3.2 or newer), BLAKE2b by Python. Run at each new Monocypher (SPEC 7.5):
#   python tests\klock-example.py [openssl]                       the form's worked example and five more; prints EQUAL
#   python tests\klock-example.py openssl file.klock password     opens the file; prints its bytes' SHA-256
#   python tests\klock-example.py openssl file.klock password out ...and writes them to `out`, which must not exist
import hashlib, struct, subprocess, sys

openssl = sys.argv[1] if len(sys.argv) > 1 else "openssl"
PIECE = 65536   # bytes of a piece before it is locked; its check value is 16 more
MARK = b"klock\x01"   # the mark, and the form's number


def run(args, data=b""):
    return subprocess.run([openssl] + args, input=data, capture_output=True, check=True).stdout


def chacha20(key, count_and_nonce, data):   # OpenSSL's IV is the block's count, 4 bytes, then the 12-byte nonce
    return run(["enc", "-chacha20", "-K", key.hex(), "-iv", count_and_nonce.hex()], data)


def key_of(password, salt):   # Argon2id 1.3, 19,456 KiB, 2 passes, 1 lane, 64 bytes
    return run(["kdf", "-binary", "-keylen", "64", "-kdfopt", "hexpass:" + password.hex(), "-kdfopt",
                "hexsalt:" + salt.hex(), "-kdfopt", "iter:2", "-kdfopt", "memcost:19456", "-kdfopt", "lanes:1", "ARGON2ID"])


def subkey_of(key, number):
    # XChaCha20's subkey, HChaCha20 of the nonce's first 16 bytes, which are the file's own number: one subkey for the
    # whole file. A ChaCha20 block is the rounds' result plus the block's start, so the result is the block minus the
    # start; the subkey is its words 0 to 3 and 12 to 15.
    block = struct.unpack("<16I", chacha20(key[:32], number, bytes(64)))
    start = struct.unpack("<4I", b"expand 32-byte k") + struct.unpack("<4I", number)
    return struct.pack("<8I", *[(block[i] - s) & 0xFFFFFFFF for i, s in zip([0, 1, 2, 3, 12, 13, 14, 15], start)])


def padded(b):
    return b + bytes(-len(b) % 16)


def check_of(subkey, nonce, head, locked):   # Poly1305 as RFC 8439 has it, the head checked along
    poly_key = chacha20(subkey, bytes(4) + nonce, bytes(32))
    checked = padded(head) + padded(locked) + struct.pack("<QQ", len(head), len(locked))
    return bytes.fromhex(run(["mac", "-macopt", "hexkey:" + poly_key.hex(), "POLY1305"], checked).decode().strip())


def nonce_of(count, last):
    # The nonce's last 8 bytes: the piece's count from 0 in 7 bytes, high byte first, then 1 for the last piece and 0
    # for the others. ChaCha20-Poly1305's 12-byte nonce is 4 zero bytes and these 8.
    return bytes(4) + count.to_bytes(7, "big") + bytes([last])


def make(password, salt, content):
    key = key_of(password, salt)
    # The file's own number: BLAKE2b over all its bytes with the key's second half as its key, 16 bytes.
    number = hashlib.blake2b(content, key=key[32:], digest_size=16).digest()
    head, subkey, out = MARK + salt + number, subkey_of(key, number), b""
    pieces = [content[i:i + PIECE] for i in range(0, len(content), PIECE)] or [b""]
    for count, piece in enumerate(pieces):
        nonce = nonce_of(count, count == len(pieces) - 1)
        locked = chacha20(subkey, struct.pack("<I", 1) + nonce, piece)
        out += locked + check_of(subkey, nonce, head, locked)
    return head + out


def opened(password, data):
    if len(data) < 6 or data[:5] != MARK[:5] or not data[5]:
        sys.exit("not a .klock file")
    if data[5] != MARK[5]:
        sys.exit("made by a newer Kokodir: form %d" % data[5])
    if len(data) < 38 + 16:
        sys.exit("cut short")
    head, salt, number, rest = data[:38], data[6:22], data[22:38], data[38:]
    key = key_of(password, salt)
    subkey, content = subkey_of(key, number), b""
    pieces = [rest[i:i + PIECE + 16] for i in range(0, len(rest), PIECE + 16)]
    for count, piece in enumerate(pieces):
        last = count == len(pieces) - 1
        if len(piece) < 16 or (last and len(piece) == 16 and count):
            sys.exit("cut short")
        locked, nonce = piece[:-16], nonce_of(count, last)
        if check_of(subkey, nonce, head, locked) != piece[-16:]:
            sys.exit("this password does not open it" if not count else "piece %d is changed or cut" % count)
        content += chacha20(subkey, struct.pack("<I", 1) + nonce, locked)
    if hashlib.blake2b(content, key=key[32:], digest_size=16).digest() != number:
        sys.exit("the file's own number is not its bytes'")
    return content


if len(sys.argv) > 3:
    content = opened(sys.argv[3].encode(), open(sys.argv[2], "rb").read())
    print(hashlib.sha256(content).hexdigest())
    if len(sys.argv) > 4:
        open(sys.argv[4], "xb").write(content)
    sys.exit(0)

# The form's worked example (SPEC 5.14), an empty file's, and longer files by the BLAKE2b of their locked bytes: one
# whole piece, a piece and a byte, two whole pieces, three and a part. tests\unit-tests.cpp holds lock.c to the same.
password, salt = b"correct horse battery staple", bytes(range(16))
example = ("6b6c6f636b01000102030405060708090a0b0c0d0e0f3cefacd90595a211bb6d577c727b6052"
           "da5fb82e1e8286af9b82793f893ea9291b651d0e2546f7c887d1a5")
empty = ("6b6c6f636b01000102030405060708090a0b0c0d0e0f087800d6fed66f838defb0979ebd55eb"
         "ce4781833582cf9d18c7709647b5b8c5")
longer = {65536: "c5b064929cddadf54bb3c05b1cc6ce735fc623757b10455cb305534feed53551",
          65537: "d567b29d483154f241f1eb03ead5b900df5ab2a5bada7f6e70a1e7522972fc8d",
          131072: "4c9d85a701fa4f5a480cfe6b094dbf4829190316f572651081b999cd610f614d",
          200000: "b1c59052ea87bcdbac48e7927a2dac2aca0741df42a16b2f7e33600176b02779"}
made = make(password, salt, b"Sunflower88").hex()
print(made)
same = made == example and make(password, salt, b"").hex() == empty
for size, digest in longer.items():
    content = bytes((i * 7 + i // 251) & 255 for i in range(size))
    locked = make(password, salt, content)
    same = same and hashlib.blake2b(locked, digest_size=32).hexdigest() == digest and opened(password, locked) == content
print("EQUAL" if same else "DIFFERENT from\n" + example)
sys.exit(not same)
