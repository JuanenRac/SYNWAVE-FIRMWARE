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
| Simulation | `core/sim_can.hpp`, `tools/node_simulator.cpp` | bus, host and invented sensor values |

```
node_simulator [none|fan_stop|duplicate|host_lost|hw_trip] [milliseconds]
```

The tests use `tests/can_vectors.hpp`, written by `python tools/make_can_vectors.py <SYNWAVE-CORE>` (`--check` tells if it is out of date).

## Choices made here

- A node that hears a `CLAIM` with its own address answers once even while it is still listening. Without that answer, the node that claimed first would not learn of the second one and would take the slot.
- A power supply that loses the host switches its main output off with its ramp, and keeps the auxiliary one.
- An `ALARM` frame has no detail byte, so the alarms of a fan carry the number of the fan as their value.

## Not there yet

The loader and the update over the bus, the fault log (`READ_LOG` is answered as not known), pages of `INFO` other than 0, the service and update states, calibration and the gate ramp, the sequence that looks for the idle current, SocketCAN and the CAN driver of a chip. The limits of the simulated nodes are invented.
