# SYNWAVE-FIRMWARE architecture

The firmware of the controllers inside the modules: amplifier pallets, supplies and auxiliary supervisor.

The controllers use the Waveshare ESP32-P4-ETH board; no bus or module pin is wired yet. Physical protection must not depend on it.

Flow: Module sensors (simulated) -> SYNWAVE-FIRMWARE (freshness and protection) -> Compute module (bus to be decided).

## Today

A host-tested C++ core with a protection state that latches faults and treats old telemetry as unknown.

![Architecture](../images/architecture.svg)
