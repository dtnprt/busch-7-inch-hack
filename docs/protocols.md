# The two serial protocols

Found out with captures from a running system and by reading the stock app in Ghidra.

 * **[M]** seen in captures
 * **[C]** only read in the code
 * **[?]** a guess

`tools/frames.py` splits captures into frames and checks the checksums. All examples have made-up session numbers.

## Door bus

`/dev/ttyS1`, 19200 8N1

```
55 ff LEN CMD DST(2) SRC(2) SESSION DATA[LEN] CRC8
55 aa CMD CRC-of-that-frame CRC8                        acknowledge
```

 * `LEN` is the number of data bytes. With bit `0x40` set, the frame has two more bytes. [M]
 * CRC-8: polynomial `0x81` reflected, start 0, result inverted, over everything before it [M]
 * Replies have the command number plus `0x80`.
 * Addresses: indoor panel `10 01`, outdoor station `20 01` [M]

| CMD | Meaning | |
|---|---|---|
| `01` | The door bell rings: `20 01` to `10 01`, data `00 11 00 00` | [M] |
| `02` | Hang up, data `00`. Comes with a new session number, not with that of the call | [M] |
| `03` | Pick up | [C] |
| `04` | Connect to the camera, data `01` | [M] |
| `0a` | Is the line free? Sent to `30 00`, reply `8a`: `00` free, `12` busy | [M] |
| `11` | Floor call | [M] |
| `52` | Comes right before an automatic hang up, purpose unknown | [M] |

The command for the door opener is known, but it is not documented here.

A call that nobody answers:

```
20 01 -> 30 01   0a   may I?
30 01 -> 20 01   8a   yes
20 01 -> 10 01   01   ring
10 01 -> 20 01   81   the main panel confirms
                      about 30 seconds later
20 01 -> 10 01   02   hang up
10 01 -> 20 01   82
```

If there are several panels, they all have the address `10 01`. Only the one that is set up as main panel sends `81` and `82`. If your own software replaces the main panel, it has to answer. If it replaces another one, it must stay quiet.

## free@home

`/dev/ttyS0`, 57600 8E1

```
CTRL LEN(2) PAYLOAD[LEN] CRC16(2)                       big endian
```

 * CRC-16: polynomial `0x1021`, start `0x1d0f`, over everything before it [M]
 * `CTRL` bits 0-1: 0 = system, 1 = data. Bits 3-5: running number. Bits 6-7 count down when a frame is repeated. [M]
 * Acknowledge: one byte, `07 | number << 3` [M]. Without it, the frame is repeated after 100 ms [C].

System frames, first payload byte: `20` a list begins, `50` the list is complete (the last two bytes are the number of channels), `41` bus is up, `40` bus is down.

Data frames:

| Payload | Meaning | |
|---|---|---|
| `00 CH DP ...` | Description of a channel with its name in UTF-8 | [M] |
| `18 CH DP VALUE` | Value from the bus | [M] |
| `11 CH DP` | Read | [M] |
| `10 CH DP VALUE` | Write | [M] |

The panel only knows the channels that the System Access Point has assigned to it. Channels 0 to 15 are the tiles on the screen, 16 to 28 belong to the door system, 29 are the settings, 30 and up are windows and doors. The function IDs in the descriptions are the official ones, see `functionIds.ts` in [Busch-Jaeger/node-free-at-home](https://github.com/Busch-Jaeger/node-free-at-home).

Values from the bus:

| DP | Meaning | |
|---|---|---|
| `01` / `02` | On or off / brightness in percent | [C] |
| `03`, `04`, `05` | Blind: moving, position, slats | [C] |
| `06` | Set temperature, KNX DPT 9 (`0c 01` = 20.5 °C) | [M] |
| `07` | Difference between the set temperature and the base value, DPT 9 | [M] |
| `0a` | Thermostat on or off | [M] |
| `0b` | Thermostat state, bits: `01` comfort, `02` standby, `04` eco, `08` frost protection, `20` heating mode, `40` inactive | [M] |
| Channel 29, `01` / `02` | Date / time | [M] |
| Channel 30 and up, `01` / `02` | Window: `01` = not closed / position, `55` = tilted | [M] |

Commands from the panel:

| DP | Meaning | Value |
|---|---|---|
| `81` | On, off | 0 or 1 |
| `82` | Dim | like KNX DPT 3: 9 = up, 1 = down, 8 or 0 = stop |
| `83` | Brightness | 0 to 100 [C] |
| `84` / `85` | Blind position / slats | [C] |
| `88` | Scene | |
| `89` | Thermostat, **offset** to the base value, not a temperature | DPT 9, two bytes |
| `8b`, `8c` | Thermostat eco or comfort, on or off | |

`89` is a nice trap: send 20.5 as a temperature and the thermostat jumps to its maximum of 35 °C. The base value is `06` minus `07`.

The room temperature itself is not sent to the panel. For that and for everything the panel does not know, the official local API of the System Access Point is the better way.
