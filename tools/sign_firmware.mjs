#!/usr/bin/env node
// SYNWAVE-FIRMWARE - signs a firmware image on the computer of the maintainer. The private key stays outside every repository.
// Copyright (C) 2026 JuanenRac (Electro Hobby 3D) <electrohobby3d@gmail.com>. GPL-3.0-or-later.
//
//   node tools/sign_firmware.mjs --key FILE IMAGE    writes IMAGE.sig.json
//
// IMAGE is named <component>-<version>-<board>-app.bin, as the build workflow writes it.
//
//   node tools/sign_firmware.mjs --can --family pa|psu|fan|input --version X.Y.Z --counter N
//        --boards MIN-MAX [--key-number 1] --key FILE PROGRAM     writes PROGRAM.swfw
//
// The second form packs an image for the loader of a node: a header of 256 bytes (core/boot_loader.hpp) and the program.

import { createHash, createPrivateKey, sign } from "node:crypto";
import { readFileSync, writeFileSync } from "node:fs";
import { basename } from "node:path";

const fail = (message) => {
  console.error(message);
  process.exit(1);
};
const args = process.argv.slice(2);

function packCan(rest) {
  const usage = "usage: sign_firmware.mjs --can --family pa|psu|fan|input --version X.Y.Z --counter N --boards MIN-MAX [--key-number 1] --key FILE PROGRAM";
  const program = rest.pop();
  const options = new Map();
  while (rest.length >= 2) options.set(rest.shift(), rest.shift());
  const family = { pa: 1, psu: 2, fan: 3, input: 4 }[options.get("--family")];
  const version = /^([0-9]{1,3})\.([0-9]{1,3})\.([0-9]{1,3})$/.exec(options.get("--version") ?? "");
  const boards = /^([0-9]{1,3})-([0-9]{1,3})$/.exec(options.get("--boards") ?? "");
  const counter = Number(options.get("--counter"));
  const keyNumber = Number(options.get("--key-number") ?? "1");
  const whole = (value, low, high) => Number.isInteger(value) && value >= low && value <= high;
  if (rest.length !== 0 || program === undefined || family === undefined || version === null || boards === null || !options.has("--key")) fail(usage);
  const numbers = [...version.slice(1), ...boards.slice(1)].map(Number);
  if (!numbers.every((value) => whole(value, 0, 255)) || !whole(counter, 0, 65535) || !whole(keyNumber, 1, 2) || numbers[3] > numbers[4]) fail(usage);
  const data = readFileSync(program);
  if (data.length === 0) fail("the program is empty");
  const header = Buffer.alloc(256);
  header.write("SWFW", 0, "ascii");
  header.writeUInt16LE(1, 4);
  header.writeUInt8(family, 6);
  header.writeUInt8(numbers[3], 8);
  header.writeUInt8(numbers[4], 9);
  header.writeUInt16LE(counter, 10);
  header.set(numbers.slice(0, 3), 12);
  header.writeUInt32LE(data.length, 16);
  createHash("sha256").update(data).digest().copy(header, 32);
  header.writeUInt32LE(keyNumber, 64);
  sign(null, header.subarray(0, 192), createPrivateKey(readFileSync(options.get("--key")))).copy(header, 192);
  writeFileSync(`${program}.swfw`, Buffer.concat([header, data]));
  console.log(`${program}.swfw written`);
}

if (args[0] === "--can") {
  packCan(args.slice(1));
  process.exit(0);
}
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
