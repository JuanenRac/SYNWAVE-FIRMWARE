# Input modules (simulation only)

The modules that bring an MPX, AES3 or analogue signal into the unit over Ethernet. Their logic is portable C++17 in
`core/`, tried on a PC. No converter or receiver is driven, nothing has run on hardware and the contract is a proposal.
The modules have no part in the RF.

| Montage | Sampling | Per packet of 1 ms |
|---|---|---|
| MPX | 192 kHz, one channel | 576 bytes of L24 |
| AES3 and analogue audio | 48 kHz, two channels | 288 bytes of L24 |
| not set | | sends nothing |

- **Off from factory.** Nothing is sent until the unit enables the stream and gives a unicast IPv4 destination and a port
  from 1024 (5004 if not said).
- **State in the packet:** a one byte header extension (RFC 8285), identifier 1, four bytes: the flags (1 signal present,
  2 locked, 4 clipping, 8 calibrated, 16 test tone, 32 not PCM), the montage and the peak of the packet in 16 bits.
- **Without a usable signal** the packets go on with zeros. On AES3, no lock, a parity or validity error or data that is
  not PCM; the signal returns after 500 ms good in a row.
- **Gain and direct component:** -20 to +20 dB with a 50 ms fade; on the multiplex the mean of the last 10 s is taken
  away, one count per sample at most.
- **Pairing:** a press of the button opens 60 s in which one key of 256 bits is handed over; only its SHA-256 is kept.
  Holding the button 10 s erases it.

## Requests

JSON. `core/input_api.hpp` answers them; whoever holds it opens the port. The contract says HTTPS and TLS is not written.

| Path | Method | Key | What |
|---|---|---|---|
| `/v1/identity` | GET | no | type, serial, revisions, formats, calibration |
| `/v1/pair` | POST | no, button | the key, once per press |
| `/v1/status` | GET | yes | state, lock, level, clipped packets, packets, uptime |
| `/v1/stream` | GET, PUT | yes | `enabled`, `destination`, `port`, `test_tone` |
| `/v1/input` | GET, PUT | yes | `gain_db`, `termination` |
| `/v1/firmware` | GET, PUT | yes | `enabled` (off from factory) and the state of the update |
| `/v1/firmware` | POST | yes | a signed image, with a list of publication keys before it or without one |
| `/v1/firmware/confirm` | POST | yes | keeps the image on trial |

The key goes in `Authorization: Bearer <key>`. Its page is `core/input_page/` (eight languages).

## Signed update and publication keys

The image is the one of the loader of the nodes (`core/boot_loader.hpp`, family 4). It is taken only when the update is
on and the stream is off; it gets one start, and without a confirmation in 60 s the previous image comes back.

The module holds the public halves of a root key and of its spare. A list signed by one of them names the publication
keys that are good (`core/publication_list.hpp`), with a number that only goes up; a key that is left out is revoked. A
list that would leave the running image without a key is refused, so a change of key takes three steps: a list with both
keys and an image signed with the new one, its confirmation, and a list without the old one.

```
node tools/sign_firmware.mjs --list --number 2 --key-1 old.pub.pem --key-2 new.pub.pem --root-key /path/outside/root.pem keys.swpk
node tools/sign_firmware.mjs --can --family input --version 0.1.0 --counter 2 --boards 1-1 --key-number 2 --key /path/outside/new.pem program.bin
cat keys.swpk program.bin.swfw > update.bin
```

## Simulator

```
input_simulator                                       # a whole story without a network
input_simulator --listen 8080 --demo . --montage mpx  # Linux: page on http://127.0.0.1:8080/
curl -X POST http://127.0.0.1:8080/sim/button         # the press of the button
```

Also `/sim/erase`, `/sim/signal_off` and `/sim/signal_on`. `--demo DIR` writes `update.swfw` to try the update from the
page; `--send` sends the RTP packets to the destination that was set. Its keys are made on the spot and thrown away.

## Not there yet

TLS and the fingerprint of its certificate, announcing the service on the network (the simulator only prints its record),
the drivers of the converter and the receiver, the temperature, a platform for a chip, and the list of publication keys
for the nodes on the CAN bus and for the ESP32-P4 image.
