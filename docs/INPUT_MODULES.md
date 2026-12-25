# Input modules (simulation only)

The modules that bring an MPX, AES3 or analogue signal into the unit over Ethernet. `core/input_node.hpp` holds their
logic as portable C++17, tried on a PC. No converter, receiver or network is driven, nothing has run on hardware and the
contract is a proposal. The modules have no part in the RF.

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
- **Pairing:** a press of the button opens 60 s in which one key of 256 bits is taken; holding it 10 s erases it.

Not there yet: the HTTPS routes, discovery on the network, the signed update of these modules, the drivers of the
converter and the receiver, and the removal of the direct component of the multiplex.
