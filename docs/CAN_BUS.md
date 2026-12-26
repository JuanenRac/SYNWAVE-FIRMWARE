# Bus of the module controllers

The compute module talks to the controllers of the amplifier modules, the drivers, the power supplies and the fan board over one CAN bus. What is here is portable C++17 tried on a PC with a **simulated** bus: there is no CAN driver for any chip, no pin is wired and nothing has run on hardware. The contract (identifiers, messages, orders, alarms and shared frames) is `schemas/catalog/can.json` of SYNWAVE-CORE.

| Part | File | What it does |
|---|---|---|
| Frames | `core/can_protocol.hpp` | CAN 2.0A, identifier `class << 8 \| message << 5 \| address`; a value not measured is marked invalid, never sent as zero |
| Address | `core/address_claim.hpp` | the position of the slot (with parity), one `CLAIM` per try, silence until won |
| States | `core/node_states.hpp` | nothing goes up from off on its own; a cut of the circuit latches a fault |
| Common node | `core/can_node.hpp` | heartbeats, host timeout (300 ms), orders and their answers, alarms, bus-off |
| Fan board | `core/fan_node.hpp` | in doubt, full speed; an order to mute the RF never stops the fans |
| Amplifier or driver | `core/pa_node.hpp` | measurements, bias inside its limits, request for less power |
| Power supply | `core/psu_node.hpp` | auxiliary output first on and last off; without the host the main output goes down and off |
| Loader | `core/boot_loader.hpp` | two signed images, one boot to confirm a new one, way back |
| Update over the bus | `core/fw_update.hpp` | segments, blocks of 32 frames, CRC-32C and signature before anything is activated |
| Fault log | `core/fault_log.hpp` | 64 records of 32 bytes with CRC, and the counters of life |
| Simulation | `core/sim_can.hpp`, `core/sim_update.hpp`, `tools/node_simulator.cpp` | bus, host, flash, throwaway keys and invented sensor values |

```
node_simulator [none|fan_stop|duplicate|host_lost|hw_trip|update] [milliseconds]
```

The tests use `tests/can_vectors.hpp`, written by `python tools/make_can_vectors.py <SYNWAVE-CORE>` (`--check` tells if it is out of date).

## Update and loader

The flash, the reset and the keys of the tests are **simulated**: no chip is written and no jump is made.

- An image is a header of 256 bytes and the program (layout in `core/boot_loader.hpp` and in the contract). No key is built into the loader of this repository: whoever builds it gives up to two public keys. `node tools/sign_firmware.mjs --can` packs and signs an image with a key kept outside every repository.
- An update is taken only while the host says that bias is not permitted and the outputs of the node are off. A lost host, bias permitted again or 10 s without a frame stop it. While it lasts the node says `UPDATE`, nothing can be switched on and the fans run at full speed.
- A new image gets one boot. Without `CONFIRM` in 60 s, or after another reset, the loader goes back. Until confirmed, nothing can be switched on. The security counter only rises with `CONFIRM`, and an older image is not booted.

## Fault log, INFO and service

- Every alarm and every start is written to a ring of 64 records. `READ_LOG` takes the low 16 bits of the number of a record and answers with 7 `LOG_DATA` frames. A measurement that was not there is stored as `0x8000`.
- `READ_INFO` gives pages 0 to 5. What nobody has told the node (limits, calibration) reads as zero, with the calibration marked missing.
- A module goes to `SERVICE` with a `GATE_TRIM` while the host says the equipment is in service (host flag 2) and bias is not permitted. The gates stay off; a trim is at most 50 mV at once and 200 mV in all. Ten minutes without one, `INHIBIT` or `SET_STATE` to off end it.

## Choices made here

- A node that hears a `CLAIM` with its own address answers once even while it is still listening. Without that answer, the node that claimed first would not learn of the second one and would take the slot.
- A power supply that loses the host switches its main output off with its ramp, and keeps the auxiliary one.
- An `ALARM` frame has no detail byte, so the alarms of a fan carry the number of the fan as their value.

## Not there yet

The list of publication keys signed by a root key over the bus (only the input module reads it, `docs/INPUT_MODULES.md`; here the loader takes fixed public keys), the loader program of a chip and its watchdog, updates over Ethernet, calibration and the gate ramp, the sequence that looks for the idle current, the measurements of the 10 s around a fault, SocketCAN and the CAN driver of a chip. The limits of the simulated nodes are invented.
