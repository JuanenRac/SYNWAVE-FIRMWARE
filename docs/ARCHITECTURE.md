# SYNWAVE-FIRMWARE architecture

The firmware of the controllers inside the modules: amplifier pallets, supplies and auxiliary supervisor.

The microcontroller is not chosen yet. Physical protection must not depend on it.

Flow: Module sensors (simulated) -> SYNWAVE-FIRMWARE (freshness and protection) -> Compute module (bus to be decided).

## Today

A host-tested C++ core with a protection state that latches faults and treats old telemetry as unknown.

![Architecture](../images/architecture.svg)
