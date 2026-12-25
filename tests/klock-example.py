# A .klock file (docs/SPEC.md 5.14) made and opened without Kokodir's code and without Monocypher: Argon2id, ChaCha20
# and Poly1305 by OpenSSL (3.2 or newer), BLAKE2b by Python. Run at each new Monocypher (SPEC 7.5):
#   python tests\klock-example.py [openssl]                       the form's worked example and more; prints EQUAL
#   python tests\klock-example.py openssl file.klock password     opens the file; prints its bytes' SHA-256
#   python tests\klock-example.py openssl file.klock password out ...and writes them to `out`, which must not exist
#   python tests\klock-example.py openssl file.klock password out rescue
#       ...of a damaged file, what its other pieces hold: a piece that does not open is as many 0 bytes in `out`
# A file is opened piece by piece, about 1 MB a second, so one of any size takes little memory.
import hashlib, io, os, struct, subprocess, sys

openssl = sys.argv[1] if len(sys.argv) > 1 else "openssl"
PIECE = 65536   # bytes of a piece before it is locked; its check value is 16 more
MARK = b"klock\x01"   # the mark, and the form's number


class Refused(Exception):   # what is no locked file of this form, or does not open
    pass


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


def make(password, salt, content, wrong=""):
    key = key_of(password, salt)
    # The file's own number: BLAKE2b over all its bytes with the key's second half as its key, 16 bytes. (`wrong`: a
    # file as no maker should make it, with another file's number or an empty piece after the others.)
    number = hashlib.blake2b(b"other" if wrong == "number" else content, key=key[32:], digest_size=16).digest()
    head, subkey, out = MARK + salt + number, subkey_of(key, number), b""
    pieces = ([content[i:i + PIECE] for i in range(0, len(content), PIECE)] or [b""]) + [b""] * (wrong == "piece")
    for count, piece in enumerate(pieces):
        nonce = nonce_of(count, count == len(pieces) - 1)
        locked = chacha20(subkey, struct.pack("<I", 1) + nonce, piece)
        out += locked + check_of(subkey, nonce, head, locked)
    return head + out


def opened(password, source, out=None, rescue=False):
    # The bytes of the locked file read from `source`, written to `out` piece by piece: their SHA-256, and the counts
    # of the pieces that did not open. Only a rescue goes on after one: its bytes are 0 then, so that the ones after
    # stay where they were.
    head = source.read(38)
    if len(head) < 6 or head[:5] != MARK[:5] or not head[5]:
        raise Refused("not a .klock file")
    if head[5] != MARK[5]:
        raise Refused("made by a newer Kokodir: form %d" % head[5])
    piece = source.read(PIECE + 16)
    if len(head) < 38 or len(piece) < 16:
        raise Refused("cut short")
    key = key_of(password, head[6:22])
    subkey, lost, count = subkey_of(key, head[22:38]), [], 0
    number, digest = hashlib.blake2b(key=key[32:], digest_size=16), hashlib.sha256()
    while True:
        after = source.read(PIECE + 16)   # none: this piece is the file's last
        locked, nonce = piece[:-16], nonce_of(count, not after)
        fits = len(piece) > 16 or (len(piece) == 16 and not count)   # an empty piece is an empty file's one piece
        if fits and check_of(subkey, nonce, head, locked) == piece[-16:]:
            plain = chacha20(subkey, struct.pack("<I", 1) + nonce, locked)
        elif rescue:
            lost.append(count)
            plain = bytes(len(locked))
        else:
            raise Refused("this password does not open it" if not count else "piece %d is changed or cut" % count)
        number.update(plain)
        digest.update(plain)
        if out:
            out.write(plain)
        if not after:
            break
        piece, count = after, count + 1
    if len(lost) > count:   # every one of them
        raise Refused("no piece opens: the password is another, or nothing is left to rescue")
    if not lost and number.digest() != head[22:38]:
        raise Refused("the file's own number is not its bytes'")
    return digest.hexdigest(), lost


if len(sys.argv) > 3:
    out = open(sys.argv[4], "xb") if len(sys.argv) > 4 else None
    try:
        with open(sys.argv[2], "rb") as source:
            digest, lost = opened(sys.argv[3].encode(), source, out, sys.argv[5:] == ["rescue"])
    except BaseException as said:   # nothing is left of a file that did not open, whatever stopped it
        if out:
            out.close()
            os.remove(sys.argv[4])
        if isinstance(said, Refused):
            sys.exit(str(said))
        raise
    if out:
        out.close()
    print(digest)
    sys.exit("did not open, 0 bytes in their place: piece " + ", ".join(map(str, lost)) if lost else 0)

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


def opens(locked, rescue=False, word=password):   # in memory: the bytes that come out, the pieces that do not open
    out = io.BytesIO()
    lost = opened(word, io.BytesIO(locked), out, rescue)[1]
    return out.getvalue(), lost


def refuses(why, locked, **how):
    try:
        opens(locked, **how)
    except Refused as said:
        return str(said) == why
    return False


made = make(password, salt, b"Sunflower88").hex()
print(made)
same = made == example and make(password, salt, b"").hex() == empty
same = same and opens(bytes.fromhex(example)) == (b"Sunflower88", []) and opens(bytes.fromhex(empty)) == (b"", [])
for size, digest in longer.items():
    content = bytes((i * 7 + i // 251) & 255 for i in range(size))
    locked = make(password, salt, content)
    same = same and hashlib.blake2b(locked, digest_size=32).hexdigest() == digest and opens(locked) == (content, [])
# The last of them, of four pieces, damaged. Nothing is given of such a file, as Kokodir gives nothing; a rescue gives
# what the other pieces hold, and 0 bytes for the piece that does not open.
second, first, cut = bytearray(locked), bytearray(locked), locked[:-20]
second[38 + PIECE + 16 + 5] ^= 1
first[38 + 5] ^= 1
same = same and refuses("piece 1 is changed or cut", bytes(second))
same = same and opens(bytes(second), True) == (content[:PIECE] + bytes(PIECE) + content[2 * PIECE:], [1])
same = same and refuses("this password does not open it", bytes(first))
same = same and opens(bytes(first), True) == (bytes(PIECE) + content[PIECE:], [0])
same = same and refuses("piece 3 is changed or cut", cut)
same = same and opens(cut, True) == (content[:3 * PIECE] + bytes(size - 3 * PIECE - 20), [3])
# With another password no piece opens, and a rescue gives nothing either; nor of a file of one piece, damaged.
same = same and refuses("this password does not open it", locked, word=b"another password")
same = same and refuses("no piece opens: the password is another, or nothing is left to rescue", locked, rescue=True,
                        word=b"another password")
same = same and refuses("no piece opens: the password is another, or nothing is left to rescue",
                        bytes.fromhex(example[:-2] + "a4"), rescue=True)
# Every piece opens, and the file's own number is another file's: not opened, with a rescue or without.
for rescue in (False, True):
    same = same and refuses("the file's own number is not its bytes'", make(password, salt, content, "number"),
                            rescue=rescue)
# An empty piece after a whole one: the form has none, as an empty piece is an empty file's one piece.
extra = make(password, salt, bytes(PIECE), "piece")
same = same and refuses("piece 1 is changed or cut", extra) and opens(extra, True) == (bytes(PIECE), [1])
print("EQUAL" if same else "DIFFERENT from\n" + example)
sys.exit(not same)
