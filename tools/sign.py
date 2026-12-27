#!/usr/bin/env python3
"""Firmware signing for the on-device update check (Ed25519).

  tools/sign.py keygen          create the signing key and write its public half into src/adrn/update_key.h
  tools/sign.py sign <file>     print the signature of <file> as 128 hex characters
  tools/sign.py verify <file> <hex>   check a signature against the public key in src/adrn/update_key.h
  tools/sign.py keyset          exit 0 when update_key.h holds a key (firmware built from it requires signatures)

The private key is read from $ADRN_SIGNING_KEY, or signing_key.pem in the project folder (git-ignored).
Keep it private and keep a copy: devices built with its public half accept only firmware signed with it.
"""
import os, sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
KEY = os.environ.get("ADRN_SIGNING_KEY") or os.path.join(ROOT, "signing_key.pem")
HEADER = os.path.join(ROOT, "src", "adrn", "update_key.h")

def load():
    with open(KEY, "rb") as f:
        return serialization.load_pem_private_key(f.read(), password=None)

def public_bytes(key):
    return key.public_key().public_bytes(serialization.Encoding.Raw, serialization.PublicFormat.Raw)

def write_header(pub):
    rows = [", ".join("0x%02x" % b for b in pub[i:i + 8]) for i in range(0, 32, 8)]
    with open(HEADER, "w") as f:
        f.write("// Public half of the firmware signing key (tools/sign.py keygen). The update check installs only\n"
                "// images whose signature in release.json verifies against it. All zeros: signatures are not required.\n"
                "#pragma once\n#include <stdint.h>\n"
                "static const uint8_t UPDATE_PUBKEY[32] = {\n    " + ",\n    ".join(rows) + "\n};\n")

def header_key():
    """The 32 bytes compiled into the firmware, or None when the header is missing."""
    import re
    try:
        text = open(HEADER).read()
    except OSError:
        return None
    body = text[text.index("{") + 1:text.index("}")]
    vals = bytes(int(v, 16) for v in re.findall(r"0x([0-9a-fA-F]{2})", body))
    return vals if len(vals) == 32 else None

def main(argv):
    if len(argv) == 2 and argv[1] == "keyset":       # before the crypto import: a machine without the package must not read as "no key"
        pub = header_key()
        sys.exit(0 if pub and any(pub) else 1)
    global serialization, Ed25519PrivateKey, Ed25519PublicKey
    from cryptography.hazmat.primitives import serialization
    from cryptography.hazmat.primitives.asymmetric.ed25519 import Ed25519PrivateKey, Ed25519PublicKey
    if len(argv) == 2 and argv[1] == "keygen":
        if os.path.exists(KEY):
            sys.exit("%s already exists; delete it yourself if you really want a new key" % KEY)
        key = Ed25519PrivateKey.generate()
        fd = os.open(KEY, os.O_WRONLY | os.O_CREAT | os.O_EXCL, 0o600)
        with os.fdopen(fd, "wb") as f:
            f.write(key.private_bytes(serialization.Encoding.PEM, serialization.PrivateFormat.PKCS8, serialization.NoEncryption()))
        write_header(public_bytes(key))
        print("private key: %s\npublic key written to %s" % (KEY, HEADER))
    elif len(argv) == 2 and argv[1] == "header":
        write_header(public_bytes(load())); print("public key written to %s" % HEADER)
    elif len(argv) == 3 and argv[1] == "sign":
        with open(argv[2], "rb") as f:
            print(load().sign(f.read()).hex())
    elif len(argv) == 4 and argv[1] == "verify":
        # against the key the devices hold (update_key.h), not the private key's own public half: a wrong
        # signing_key.pem must fail here, not on every device
        pub = header_key()
        if not pub or not any(pub):
            sys.exit("no public key in %s" % HEADER)
        with open(argv[2], "rb") as f:
            Ed25519PublicKey.from_public_bytes(pub).verify(bytes.fromhex(argv[3]), f.read())
        print("signature ok")
    else:
        sys.exit(__doc__)

if __name__ == "__main__":
    main(sys.argv)
