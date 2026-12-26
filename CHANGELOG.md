# Changelog

All notable changes to this project are documented here.

## [Unreleased]

- Project manifest: maturity `functional`, shown by the README files and the banner. Tried with automated tests and simulation, not on real hardware.

## [0.0.3] - Input module node on simulated hardware

- Logic of an input module (MPX, AES3 or analogue audio) on SIMULATED hardware (`core/input_node.hpp`): RTP packets of one millisecond in L24 with the state of the signal in a header extension, a unicast destination without which nothing is sent (off from factory), zeros and the reason when the signal is not usable, and pairing only within the minute after a button press. HTTPS, discovery and the drivers are not written. `docs/INPUT_MODULES.md`.
- CI: the CodeQL actions are updated to their current revision.
- Requests of the simulated input module (`core/input_api.hpp`): identity, pairing, status, stream and input settings. Everything but the identity and the pairing needs the key of the pairing; a change is taken whole or not at all.
- The input module keeps its settings in two checked copies across a loss of power, and of the pairing key only its SHA-256.
- The input module applies a gain of -20 to +20 dB with a 50 ms fade, counts the clipped packets and takes the direct component of the multiplex away.
- Signed update of the input module on a SIMULATED flash, off from factory: it waits for the stream to be off, and the new image is kept only when it is confirmed.
- List of publication keys signed by a root key or its spare, with a number that only goes up (`core/publication_list.hpp`): the input module refuses a revoked key, and a list that would leave the running image without a key. The boot loader never checks against an empty key slot. No key is built in.
- `tools/sign_firmware.mjs --list` writes that list.
- Local page of the input module in eight languages (`core/input_page/`), with the access key hidden behind a button that shows it.
- `tools/input_simulator.cpp`: the simulated module on a PC, with its page and requests on the local computer only (plain HTTP, Linux), a demo image to try the update and, on request, its RTP packets over UDP.

## [0.0.2] - Node loader, fault log and module bus on simulated hardware

- README (eight languages) and architecture page: what the repository does today and the current number of automated tests.
- CI: a push starts the workflow only on `main`, so a pull request is checked once.
- README (eight languages): the number of automated tests.
- Node loader and update over the bus, on a SIMULATED flash: signed images in two zones, one boot to confirm a new one and way back without it, updates only with the RF inhibited and the outputs off. `tools/sign_firmware.mjs --can` packs the images. No key is built in and no chip is written.
- Node fault log (`READ_LOG`), pages 0 to 5 of `INFO`, counters of life, and the `SERVICE` and `UPDATE` states. `docs/CAN_BUS.md`.
- README (eight languages): the number of automated tests.
- Bus of the module controllers: the frames of the protocol (checked against the shared vectors of SYNWAVE-CORE), the claim of the address of a slot, the table of states, and SIMULATED nodes of the fan board, an amplifier module or driver and a power supply on a simulated bus (`tools/node_simulator.cpp`). No pin or bus is driven; nothing has run on hardware. `docs/CAN_BUS.md`.
- The project manifest and the texts of the README files (eight languages) describe what the repository does today in place of calling it a skeleton.
- README (eight languages): the quick facts give the number of automated tests. The list of repositories includes SYNWAVE-IOS.

### Changed

- Project manifest: `evidence` is now `simulator`, from `tests/test_address_claim.cpp` (modules on a simulated CAN bus, `ctest`). The maturity does not change; nothing has run on hardware.

## [0.0.1] - Test coverage and documentation

- Repository skeleton: Host-tested protection state that latches faults and treats old telemetry as unknown.

### Added

- Tests of the node core across cuts: a power cut at every byte of a settings save, changed bytes in a stored copy and in a signature file from fixed seeds, downloads that stop, and the exact limits of settings, console commands and versions. Host only.
- Basics of the module controllers in `core/`: settings kept in two checked copies, identity and status as JSON, signed updates (Ed25519) by direct package or from GitHub releases, both off by default and only when the RF is declared safe, and rollback of an image that is not confirmed. Signing tool (`tools/sign_firmware.mjs`) and a simulated controller (`tools/module_simulator.cpp`). Tried only on a PC; `docs/NODE_BASICS.md`.
- Build workflow that packs the ESP32-P4 images unsigned, one per chip revision family (not run on a board).
- Waveshare ESP32-P4-ETH (`core/esp32p4/`): settings kept in NVS and changed on the serial port, the two OTA slots, Ethernet through its IP101 PHY with DHCP or a fixed address, and the two ways of updating (both off by default). The image drives no RF output or gate. Steps to write the board in `docs/FLASHING.md`. Not tried on the board.
- Deterministic tests of the limits and failure paths of the protection state: freshness at the exact limit, limit zero and the largest 32-bit values, a fault that wins over stale data, a fault that stays after the cause is gone, a clear refused without fresh data or while the cause is present, repeated clears and a new fault after a clear. Nothing verified on hardware.

### Changed

- README (eight languages) brought up to date from the shared sources: what is here today and the features row of the status table now say what is in the repository.
- README (eight languages) and architecture page brought up to date from the shared sources: microcontrollers chosen by place and the CAN bus.
- The name and e-mail of the author are now in the file headers and in an author section of the README in the eight languages.
- README (eight languages): SYNWAVE-UPDATER added to the related repositories.
- The workflows use the newer pinned versions of the actions they call.
