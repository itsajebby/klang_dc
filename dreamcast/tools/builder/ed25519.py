"""Ed25519 (RFC 8032) in pure Python, for the builder's update check: verify (the windows) and sign (release.py). Python's
standard library has no Ed25519 and the builder takes no new framework. Not constant time: the signing key lives on one
trusted machine and is used by release.py only; verification handles public data.

    ed25519.py keygen [--key PATH] [--public PATH]   # the release key: PATH (default ~/.config/klang/release_ed25519, mode 600,
                                                     # a 32-byte seed in hex) and its public key in hex (default builder/release_key.txt)
    ed25519.py sign FILE [--key PATH] [--out FILE.sig]
    ed25519.py verify FILE SIG [--public KEYFILE-or-hex]
    ed25519.py selftest                              # RFC 8032's test vectors
"""

import argparse
import hashlib
import os
import sys
from pathlib import Path

P = 2 ** 255 - 19
Q = 2 ** 252 + 27742317777372353535851937790883648493
D = -121665 * pow(121666, P - 2, P) % P
I = pow(2, (P - 1) // 4, P)
DEFAULT_KEY = Path.home() / ".config/klang/release_ed25519"
DEFAULT_PUBLIC = Path(__file__).resolve().parent / "release_key.txt"


def _h(m: bytes) -> bytes:
    return hashlib.sha512(m).digest()


def _inv(x: int) -> int:
    return pow(x, P - 2, P)


def _recover_x(y: int, sign: int):
    if y >= P:
        return None
    x2 = (y * y - 1) * _inv(D * y * y + 1) % P
    if x2 == 0:
        return None if sign else 0
    x = pow(x2, (P + 3) // 8, P)
    if (x * x - x2) % P:
        x = x * I % P
    if (x * x - x2) % P:
        return None
    return P - x if (x & 1) != sign else x


_GY = 4 * _inv(5) % P
_GX = _recover_x(_GY, 0)
G = (_GX, _GY, 1, _GX * _GY % P)


def _add(p, q):
    a, b = (p[1] - p[0]) * (q[1] - q[0]) % P, (p[1] + p[0]) * (q[1] + q[0]) % P
    c, d = 2 * p[3] * q[3] * D % P, 2 * p[2] * q[2] % P
    e, f, g, h = b - a, d - c, d + c, b + a
    return (e * f % P, g * h % P, f * g % P, e * h % P)


def _mul(s: int, p):
    r = (0, 1, 1, 0)
    while s:
        if s & 1:
            r = _add(r, p)
        p = _add(p, p)
        s >>= 1
    return r


def _equal(p, q) -> bool:
    return (p[0] * q[2] - q[0] * p[2]) % P == 0 and (p[1] * q[2] - q[1] * p[2]) % P == 0


def _compress(p) -> bytes:
    zi = _inv(p[2])
    x, y = p[0] * zi % P, p[1] * zi % P
    return int.to_bytes(y | ((x & 1) << 255), 32, "little")


def _decompress(s: bytes):
    if len(s) != 32:
        return None
    y = int.from_bytes(s, "little")
    sign = y >> 255
    y &= (1 << 255) - 1
    x = _recover_x(y, sign)
    return None if x is None else (x, y, 1, x * y % P)


def _expand(seed: bytes):
    h = _h(seed)
    a = int.from_bytes(h[:32], "little")
    a &= (1 << 254) - 8
    a |= 1 << 254
    return a, h[32:]


def public_key(seed: bytes) -> bytes:
    return _compress(_mul(_expand(seed)[0], G))


def sign(seed: bytes, message: bytes) -> bytes:
    a, prefix = _expand(seed)
    pub = _compress(_mul(a, G))
    r = int.from_bytes(_h(prefix + message), "little") % Q
    rs = _compress(_mul(r, G))
    k = int.from_bytes(_h(rs + pub + message), "little") % Q
    return rs + int.to_bytes((r + k * a) % Q, 32, "little")


def verify(public: bytes, message: bytes, signature: bytes) -> bool:
    if len(public) != 32 or len(signature) != 64:
        return False
    a, r = _decompress(public), _decompress(signature[:32])
    if a is None or r is None:
        return False
    s = int.from_bytes(signature[32:], "little")
    if s >= Q:
        return False
    k = int.from_bytes(_h(signature[:32] + public + message), "little") % Q
    return _equal(_mul(s, G), _add(r, _mul(k, a)))


def read_public(source) -> bytes:
    """a public key given as hex, or the path of a file holding it (the first hex word in it)"""
    text = str(source).strip()
    if os.path.isfile(text):
        text = Path(text).read_text().split()[0] if Path(text).read_text().split() else ""
    return bytes.fromhex(text)


VECTORS = [   # RFC 8032 section 7.1: seed, public key, message, signature
    ("9d61b19deffd5a60ba844af492ec2cc44449c5697b326919703bac031cae7f60",
     "d75a980182b10ab7d54bfed3c964073a0ee172f3daa62325af021a68f707511a", "",
     "e5564300c360ac729086e2cc806e828a84877f1eb8e5d974d873e065224901555fb8821590a33bacc61e39701cf9b46bd25bf5f0595bbe24655141438e7a100b"),
    ("4ccd089b28ff96da9db6c346ec114e0f5b8a319f35aba624da8cf6ed4fb8a6fb",
     "3d4017c3e843895a92b70aa74d1b7ebc9c982ccf2ec4968cc0cd55f12af4660c", "72",
     "92a009a9f0d4cab8720e820b5f642540a2b27b5416503f8fb3762223ebdb69da085ac1e43e15996e458f3613d0f11d8c387b2eaeb4302aeeb00d291612bb0c00"),
]


def selftest() -> None:
    for seed, public, message, signature in VECTORS:
        assert public_key(bytes.fromhex(seed)).hex() == public, "public key"
        assert sign(bytes.fromhex(seed), bytes.fromhex(message)).hex() == signature, "signature"
        assert verify(bytes.fromhex(public), bytes.fromhex(message), bytes.fromhex(signature)), "verify"
        assert not verify(bytes.fromhex(public), bytes.fromhex(message) + b"x", bytes.fromhex(signature)), "tampered message"
    print(f"ed25519: {len(VECTORS)} RFC 8032 vectors ok")


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    sub = parser.add_subparsers(dest="command", required=True)
    k = sub.add_parser("keygen")
    k.add_argument("--key", type=Path, default=DEFAULT_KEY)
    k.add_argument("--public", type=Path, default=DEFAULT_PUBLIC)
    s = sub.add_parser("sign")
    s.add_argument("file", type=Path)
    s.add_argument("--key", type=Path, default=DEFAULT_KEY)
    s.add_argument("--out", type=Path)
    v = sub.add_parser("verify")
    v.add_argument("file", type=Path)
    v.add_argument("signature", type=Path)
    v.add_argument("--public", default=str(DEFAULT_PUBLIC))
    sub.add_parser("selftest")
    options = parser.parse_args()
    if options.command == "selftest":
        selftest()
    elif options.command == "keygen":
        if options.key.exists():
            sys.exit(f"{options.key} exists: not overwritten (the release key is made once)")
        options.key.parent.mkdir(parents=True, exist_ok=True)
        seed = os.urandom(32)
        fd = os.open(options.key, os.O_WRONLY | os.O_CREAT | os.O_EXCL, 0o600)
        with os.fdopen(fd, "w") as handle:
            handle.write(seed.hex() + "\n")
        options.public.write_text(public_key(seed).hex() + "\n")
        print(f"private key {options.key} (mode 600, outside the repository: back it up); public key {options.public}")
    elif options.command == "sign":
        seed = bytes.fromhex(options.key.read_text().strip())
        out = options.out or options.file.with_name(options.file.name + ".sig")
        out.write_bytes(sign(seed, options.file.read_bytes()))
        print(f"signed {options.file} -> {out}")
    elif options.command == "verify":
        ok = verify(read_public(options.public), options.file.read_bytes(), options.signature.read_bytes())
        print("ok" if ok else "BAD SIGNATURE")
        return 0 if ok else 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
