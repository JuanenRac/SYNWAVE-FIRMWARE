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


CHECK_IMAGE = (
    "const c=require('crypto'),f=require('fs');const [key,file]=process.argv.slice(1);const i=f.readFileSync(file);"
    "process.exit(c.verify(null,i.subarray(0,192),c.createPublicKey(f.readFileSync(key)),i.subarray(192,256))?0:1)"
)
PUBLIC_OF = (
    "const c=require('crypto'),f=require('fs');"
    "process.stdout.write(c.createPublicKey(f.readFileSync(process.argv[1])).export({type:'spki',format:'pem'}))"
)
CHECK_LIST = (
    "const c=require('crypto'),f=require('fs');const [key,file]=process.argv.slice(1);const i=f.readFileSync(file);"
    "process.exit(c.verify(null,i.subarray(0,-64),c.createPublicKey(f.readFileSync(key)),i.subarray(-64))?0:1)"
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

    def test_image_for_the_loader_of_a_node(self):
        with tempfile.TemporaryDirectory() as folder:
            key = Path(folder) / "throwaway.pem"
            key.write_bytes(subprocess.run(["node", "-p", MAKE_KEY], capture_output=True, check=True).stdout)
            program = Path(folder) / "program.bin"
            program.write_bytes(b"program" * 50)
            call = ["node", str(ROOT / "tools" / "sign_firmware.mjs"), "--can", "--family", "pa", "--version", "1.2.3",
                    "--counter", "4", "--boards", "1-2", "--key", str(key), str(program)]
            subprocess.run(call, check=True, capture_output=True)
            image = Path(f"{program}.swfw").read_bytes()
            self.assertEqual((image[:4], image[6], image[8], image[9], image[10], image[12:16]), (b"SWFW", 1, 1, 2, 4, bytes([1, 2, 3, 0])))
            self.assertEqual(int.from_bytes(image[16:20], "little"), 350)
            self.assertEqual(image[32:64], hashlib.sha256(image[256:]).digest())
            subprocess.run(["node", "-e", CHECK_IMAGE, str(key), f"{program}.swfw"], check=True, capture_output=True)
            call[call.index("pa")] = "toaster"
            self.assertNotEqual(subprocess.run(call, capture_output=True).returncode, 0)

    def test_list_of_publication_keys(self):
        with tempfile.TemporaryDirectory() as folder:
            root, one, public = (Path(folder) / name for name in ("root.pem", "one.pem", "one.pub.pem"))
            for key in (root, one):
                key.write_bytes(subprocess.run(["node", "-p", MAKE_KEY], capture_output=True, check=True).stdout)
            public.write_bytes(subprocess.run(["node", "-e", PUBLIC_OF, str(one)], capture_output=True, check=True).stdout)
            out = Path(folder) / "list.swpk"
            call = ["node", str(ROOT / "tools" / "sign_firmware.mjs"), "--list", "--number", "7", "--key-2", str(public),
                    "--root-key", str(root), str(out)]
            subprocess.run(call, check=True, capture_output=True)
            data = out.read_bytes()
            self.assertEqual((len(data), data[:4], data[6], data[16]), (16 + 36 + 64, b"SWPK", 1, 2))
            self.assertEqual(int.from_bytes(data[8:12], "little"), 7)
            subprocess.run(["node", "-e", CHECK_LIST, str(root), str(out)], check=True, capture_output=True)
            call[call.index("7")] = "0"
            self.assertNotEqual(subprocess.run(call, capture_output=True).returncode, 0)

    def test_wrong_name_is_refused(self):
        with tempfile.TemporaryDirectory() as folder:
            image = Path(folder) / "image.bin"
            image.write_bytes(b"x")
            done = subprocess.run(["node", str(ROOT / "tools" / "sign_firmware.mjs"), "--key", "none", str(image)], capture_output=True)
            self.assertNotEqual(done.returncode, 0)


if __name__ == "__main__":
    unittest.main()
