# SYNWAVE-FIRMWARE architecture

The firmware of the controllers inside the modules: amplifier pallets, supplies and auxiliary supervisor.

Each microcontroller is chosen by the requirements of its place. The controllers talk to the compute module over CAN. Physical protection must not depend on them.

Flow: Module sensors (simulated) -> SYNWAVE-FIRMWARE (freshness and protection) -> Compute module (CAN bus).

## Today

A host-tested C++ core with a protection state that latches faults and treats old telemetry as unknown.

![Architecture](../images/architecture.svg)
