# SYNWAVE-FIRMWARE architecture

The firmware of the controllers inside the modules: amplifier pallets, supplies and auxiliary supervisor.

Each microcontroller is chosen by the requirements of its place. The first board the controller basics are built for is the Waveshare ESP32-P4-ETH, on Ethernet; the design has the controllers talk to the compute module over CAN, and no bus or module pin is wired yet. Physical protection must not depend on them.

Flow: Module sensors (simulated) -> SYNWAVE-FIRMWARE (freshness and protection) -> Compute module (CAN bus).

## Today

A host-tested C++ core with a protection state that latches faults and treats old telemetry as unknown. It also has the basics of the module controllers: settings kept in two checked copies, identity and status, and signed updates that are off by default, built for the Waveshare ESP32-P4-ETH and not run on a board.

A node loader with signed updates over the bus on a simulated flash, a fault log and a simulated bus with fan, amplifier and supply nodes are tried on a host; no pin or bus is driven. A simulated input module answers its requests, has its own page and takes signed updates (`docs/INPUT_MODULES.md`).

![Architecture](../images/architecture.svg)
