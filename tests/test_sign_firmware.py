"""SYNWAVE-FIRMWARE - the signing tool writes what the nodes read.

Copyright (C) 2026 JuanenRac (Electro Hobby 3D) <electrohobby3d@gmail.com>. GPL-3.0-or-later.
"""
import hashlib
import json
import shutil
import subprocess
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
MAKE_KEY = "require('crypto').generateKeyPairSync('ed25519').privateKey.export({type:'pkcs8',format:'pem'})"
CHECK = (
    "const c=require('crypto'),f=require('fs');const [key,sig]=process.argv.slice(1);const s=JSON.parse(f.readFileSync(sig));"
    "const m=`synwave-fw/1|${s.component}|${s.board}|${s.version}|${s.size}|${s.sha256}`;"
    "process.exit(c.verify(null,Buffer.from(m),c.createPublicKey(f.readFileSync(key)),Buffer.from(s.signature,'hex'))?0:1)"
)


@unittest.skipUnless(shutil.which("node"), "Node.js is not installed")
class SignFirmwareTest(unittest.TestCase):
    def test_signature_file(self):
        with tempfile.TemporaryDirectory() as folder:
            key = Path(folder) / "throwaway.pem"
            key.write_bytes(subprocess.run(["node", "-p", MAKE_KEY], capture_output=True, check=True).stdout)
            image = Path(folder) / "synwave-firmware-0.1.0-simulator-app.bin"
            image.write_bytes(b"image" * 100)
            subprocess.run(["node", str(ROOT / "tools" / "sign_firmware.mjs"), "--key", str(key), str(image)], check=True, capture_output=True)
            signature = Path(f"{image}.sig.json")
            data = json.loads(signature.read_text(encoding="utf-8"))
            self.assertEqual(
                (data["schema"], data["component"], data["board"], data["version"], data["size"], data["sha256"]),
                ("synwave-fw-update/1", "synwave-firmware", "simulator", "0.1.0", 500, hashlib.sha256(image.read_bytes()).hexdigest()),
            )
            subprocess.run(["node", "-e", CHECK, str(key), str(signature)], check=True, capture_output=True)

    def test_wrong_name_is_refused(self):
        with tempfile.TemporaryDirectory() as folder:
            image = Path(folder) / "image.bin"
            image.write_bytes(b"x")
            done = subprocess.run(["node", str(ROOT / "tools" / "sign_firmware.mjs"), "--key", "none", str(image)], capture_output=True)
            self.assertNotEqual(done.returncode, 0)


if __name__ == "__main__":
    unittest.main()
