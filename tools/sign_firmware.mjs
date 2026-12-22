#!/usr/bin/env node
// SYNWAVE-FIRMWARE - signs a firmware image on the computer of the maintainer. The private key stays outside every repository.
// Copyright (C) 2026 JuanenRac (Electro Hobby 3D) <electrohobby3d@gmail.com>. GPL-3.0-or-later.
//
//   node tools/sign_firmware.mjs --key FILE IMAGE    writes IMAGE.sig.json
//
// IMAGE is named <component>-<version>-<board>-app.bin, as the build workflow writes it.

import { createHash, createPrivateKey, sign } from "node:crypto";
import { readFileSync, writeFileSync } from "node:fs";
import { basename } from "node:path";

const fail = (message) => {
  console.error(message);
  process.exit(1);
};
const args = process.argv.slice(2);
if (args.length !== 3 || args[0] !== "--key") fail("usage: sign_firmware.mjs --key FILE IMAGE");
const match = /^(synwave-[a-z-]+)-([0-9]+\.[0-9]+\.[0-9]+(?:\.[0-9]+)?)-([a-z0-9]+)-app\.bin$/.exec(basename(args[2]));
if (match === null) fail("the image is named <component>-<version>-<board>-app.bin");
const [, component, version, board] = match;
const image = readFileSync(args[2]);
const sha256 = createHash("sha256").update(image).digest("hex");
const message = `synwave-fw/1|${component}|${board}|${version}|${image.length}|${sha256}`;
const signature = sign(null, Buffer.from(message), createPrivateKey(readFileSync(args[1]))).toString("hex");
const file = { schema: "synwave-fw-update/1", component, board, version, size: image.length, sha256, signature };
writeFileSync(`${args[2]}.sig.json`, `${JSON.stringify(file)}\n`);
console.log(`${args[2]}.sig.json written`);
