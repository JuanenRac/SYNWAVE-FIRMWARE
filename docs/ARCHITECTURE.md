# SYNWAVE-FIRMWARE architecture

The firmware of the controllers inside the modules: amplifier pallets, supplies and auxiliary supervisor.

Each microcontroller is chosen by the requirements of its place. The first board the controller basics are built for is the Waveshare ESP32-P4-ETH, on Ethernet; the design has the controllers talk to the compute module over CAN, and no bus or module pin is wired yet. Physical protection must not depend on them.

Flow: Module sensors (simulated) -> SYNWAVE-FIRMWARE (freshness and protection) -> Compute module (CAN bus).

## Today

A host-tested C++ core with a protection state that latches faults and treats old telemetry as unknown.

![Architecture](../images/architecture.svg)
