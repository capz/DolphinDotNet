"""Use the pinned libogc2 AESND mixer, including its stock DSP microcode."""
import hashlib
import os
from pathlib import Path
import subprocess
import sys


def write_changed(path, text):
    if not path.exists() or path.read_text() != text:
        path.write_text(text)


def verified(data, digest):
    if hashlib.sha256(data).hexdigest() != digest:
        raise ValueError("Pinned AESND changed, review the voice layout and DSP mixer")
    return data


upstream = Path(sys.argv[1])
build = Path("build")
ppc = Path(os.environ["DEVKITPPC"]) / "bin"
archive = Path(os.environ["DEVKITPRO"]) / "libogc2/gamecube/lib/libaesnd.a"
obj = build / "dnd-aesnd.obj"
obj.write_bytes(subprocess.check_output([ppc / "powerpc-eabi-ar", "p", archive, "aesndlib.o"]))
raw = build / "dnd-aesnd.bin"
subprocess.run([ppc / "powerpc-eabi-objcopy", "-O", "binary", "-j", ".data.aesnddspmixer",
                obj, raw], check=True)
code = verified(raw.read_bytes(), "aad1814397f8a2f18458b2edbb29360fb7436030f2ca6fe283226a96876dbb3b")
write_changed(build / "aesnddspmixer.h",
              "static u8 aesnddspmixer[] ATTRIBUTE_ALIGN(32) = {" +
              ",".join(map(str, code)) + "};\n#define aesnddspmixer_size sizeof(aesnddspmixer)\n")

# libogc2's HW_DOL path normally refills a private two-page ARAM window.
# A resident voice plays a full range already owned by the game instead.
source = verified((upstream / "libaesnd/aesndlib.c").read_bytes(),
                  "5cf6e2d42c9d9bc5e6ea6fcc4eb9f0492266d94c7046943e606f9be191512d69").decode()
entry = "static __inline__ void __aesndhandlerequest(AESNDPB *pb)\n{"
source = source.replace(entry, entry + """
    if (pb->flags & DND_RESIDENT) {
        /* A one-shot wraps onto its own silent tail, never its first sample. */
        if ((pb->flags & VOICE_ONCE) && pb->buf_curr >= pb->buf_start)
            pb->flags |= VOICE_STOPPED;
        return;
    }""", 1)
license_text = (upstream / "libogc2_license.txt").read_text()
write_changed(build / "dnd-aesnd.inc", "/* Altered by DolphinDotNet for resident voices.\n" +
              license_text + "\n*/\n" + source)
