# PlatformIO post-build step: stamp the app description (project name "ADRN" and the version from
# the VERSION file plus build date) into firmware.bin, so the device and esptool
# can tell ADRN apart from other firmware. The Arduino core would otherwise leave "arduino-lib-builder".
# Pure Python: patches the first segment, then fixes the image XOR checksum and appended SHA-256.
import datetime, hashlib, os, struct
Import("env")

def patch(source, target, env):
    path = os.path.join(env.subst("$BUILD_DIR"), "firmware.bin")
    d = bytearray(open(path, "rb").read())
    if d[0] != 0xE9: print("not an ESP image, left unchanged"); return
    nseg, hash_appended = d[1], d[23]
    version = open(os.path.join(env.subst("$PROJECT_DIR"), "VERSION")).read().strip()
    stamp = f"{version} {datetime.date.today().isoformat()}".encode()[:31]
    pos, done = 24, False
    for _ in range(nseg):
        addr, ln = struct.unpack_from("<II", d, pos); start = pos + 8
        i = d.find(struct.pack("<I", 0xABCD5432), start, start + ln)
        if i >= 0 and not done:
            old = bytes(d[i + 0x10:i + 0x50])
            d[i + 0x10:i + 0x30] = stamp.ljust(32, b"\0"); d[i + 0x30:i + 0x50] = b"ADRN".ljust(32, b"\0")
            new = bytes(d[i + 0x10:i + 0x50]); done = True
        pos = start + ln
    if not done: print("app description not found; image left unchanged"); return
    cs = (pos + 16) // 16 * 16 - 1                   # checksum byte position
    x = 0
    for a, b in zip(old, new): x ^= a ^ b
    d[cs] ^= x
    body_end = cs + 1
    if hash_appended: d[body_end:body_end + 32] = hashlib.sha256(d[:body_end]).digest()
    open(path, "wb").write(d)
    print(f"patched app description: ADRN {stamp.decode()}")

env.AddPostAction("$BUILD_DIR/${PROGNAME}.bin", patch)
