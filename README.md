# ESP32 LED "Hello World" — Field Notes

Goal: make two unknown ESP32-ish boards plugged in over USB pulse an LED rapidly
(the classic Blink "hello world"), using `arduino-cli` from the terminal.

Final result:

- **Big board** (`/dev/ttyUSB0`) — ESP32-S3 module wired to an FTDI FT232 adapter.
  Runs the full comms demo (AP + BLE peripheral).
- **Small board** (`/dev/ttyACM0`) — ESP32-C6. Runs the same comms demo
  (station + BLE central). No visible onboard LED of its own.

Both boards talk to each other wirelessly over **UDP, TCP, HTTP, ESP-NOW and BLE**,
all bidirectional (see §9).

Sketches in this tree are the *currently flashed* code:

| Sketch              | Target        | Role                  | Notes                          |
|---------------------|---------------|-----------------------|--------------------------------|
| `comms/`            | ESP32-S3 + C6 | auto (S3=AP/periph, C6=STA/central) | 5 wireless methods, both directions |

---

## 1. Hardware / tooling setup

- `arduino-cli` **1.5.1**, platform **esp32:esp32 3.3.12** (`esp32` core only).
- Two boards simultaneously:
  - `/dev/ttyACM0` — USB-Serial-JTAG (`303a:1001`) → identified generic
    "ESP32 Family Device" / "Ozobot DRVKit", but the *real* chip is **ESP32-C6**.
  - `/dev/ttyUSB0` — FT232 USB-serial bridge (`0403:6001`), board "Unknown"
    → actually an **ESP32-S3** module running on the FTDI UART.

### Port permissions (bit me over and over)

`/dev/ttyACM*`/`/dev/ttyUSB*` are `root:dialout`. The user account wasn't in
`dialout`, so every open failed with `Permission denied`.

- Quick fix per plug: `sudo chmod 666 /dev/ttyACM0 /dev/ttyUSB0`
- Permanent fix: `sudo usermod -aG dialout $USER` then re-login / `newgrp dialout`

**Important:** replugging re-creates the node and resets permissions (and can
change the port name) — re-chmod after every replug. Also note that even
`arduino-cli board list` works on a root-only port, which is misleading: it only
reads USB descriptors, it doesn't need to open the tty.

## 2. Don't trust `board list` for the chip — ask esptool

`arduino-cli board list` matched `/dev/ttyACM0` to both the generic family and
the "Ozobot DRVKit" by USB VID/PID alone. The first flash attempt
(`ozobot_drvkit`, an S3 board) failed at upload:

```
This chip is ESP32-C6, not ESP32-S3. Wrong chip argument?
```

All three were misidentified in the end:

| port       | guessed from `board list` | real chip (esptool) |
|------------|---------------------------|---------------------|
| ttyACM0    | Ozobot DRVKit / family    | **ESP32-C6**        |
| ttyUSB0    | (unknown)                 | **ESP32-S3**        |

Lesson: VID/PID matching only tells you the USB bridge, not the silicon. Verify
the chip before flashing:

```
arduino-cli upload ...            # esptool will refuse a wrong chip
# or directly:
esptool --port /dev/ttyACM0 chip-id
```

## 3. LED hardware differs — two totally different sketches

- **Plain LED** on a GPIO (classic ESP32 devkits): `pinMode` + `digitalWrite`
  / `analogWrite` PWM fade.
- **WS2812-style RGB "neoPixel"** (S3 devkit, C6 devkit GPIO8):
  needs a 24-bit serial waveform — `neopixelWrite()` / `rgbLedWrite()` built
  into the esp32 core, no libraries required.

Using the wrong one yields nothing visible (PWM on a WS2812 data pin does nothing;
`neopixelWrite` into a plain LED is a faint flicker at best).

### `neopixelWrite` on the C6: RMT channel exhaustion

The core's `rgbLedWrite()` calls `rmtInit()` on **every** call and never frees
the channel. The ESP32-C6 only has **2 RMT TX channels**, so after two pins are
used every later call fails with:

```
E (...) rmt: rmt_tx_register_to_group(152): no free tx channels
```

Effect: on a C6, one LED pin works, but a multi-pin sweep (or repeated
`neopixelWrite` on different pins) breaks. If you must sweep pins on a C6, use
`rmtInit()` + `rmtWrite()` + `rmtDeinit()` directly so channels are released
between pins (that's what `led_finder/` does).

## 4. Probing pins can kill your USB link (C6 GPIO12/13 = USB)

The first LED finder pushed **every** GPIO as an output. On the ESP32-C6 the USB
data lines are **GPIO12 (D-) and GPIO13 (D+)**. Driving those shorts the USB bus
and the whole device disappears from the system:

```
No /dev/ttyACM0, not in lsusb — until replugged
```

(Mystery solved: the C6 "kept dropping off USB" every time the sweep reached the
USB pins.) Generic chip notes:

- ESP32-C6: USB on GPIO12/13
- ESP32-S3/C3: USB-Serial-JTAG is fixed-function (not GPIO port toggled the same way)

Lesson: never blind-sweep all pins on a chip you don't know. Skip strapping/USB
pins or check the pinout first.

## 5. `Serial` on ESP32-C6 goes to UART0 by default, not USB

`esp32:esp32:esp32c6` has "CDCOnBoot" **Disabled** by default → Arduino `Serial`
maps to the hardware UART0 pins, which are *not* wired to the PC. Firmware printed
phase numbers over `Serial` and the USB port showed **zero bytes**, even though
the ESP-IDF boot logs (which use the ROM/USB-JTAG console) did appear.

Fix — compile with the menu option:

```
arduino-cli compile --fqbn esp32:esp32:esp32c6:CDCOnBoot=cdc led_finder
```

With that, `Serial` is the USB-CDC console and you can read it:
`stty -F /dev/ttyACM0 115200 raw -echo && cat /dev/ttyACM0`.

## 6. Finding an unknown LED: labeled pin sweep

When the LED pin is unknown, flash a "finder" that walks every candidate pin,
printing a phase label (`P## DIG GPIO<n>` / `P## RGB GPIO<n>`) before each test,
then watch the board and correlate. Design it so each test is long enough
(1–2 s) to spot.

- Read serial with timestamps (or phase numbers) to back-map which GPIO you saw.
- For C6 skip GPIO12/13 (USB) and use RMT channel management from §3.

## 7. FQBN gotchas on esp32 3.3.x

- `esp32_family` ("ESP32 Family Device") is a hidden VID/PID fallback; prefer the
  concrete FQBN once you know the chip (`esp32:esp32:esp32c6`, `:esp32s3`, ...).
- Menu options are appended with `:` for a single one and `,` between
  multiple. One option:
  `esp32:esp32:esp32c6:CDCOnBoot=cdc`. Two options (comma-separated):
  `esp32:esp32:esp32c6:PartitionScheme=huge_app,CDCOnBoot=cdc`.
- `upload` will happily toast a wrong board guess — esptool catches chip
  mismatch before flashing anything, which is a free safety check.

---

---

## 8. Wireless "hello world" between the two boards

Both chips have WiFi (ESP32-S3 and ESP32-C6). Setup used:

- **S3 = softAP + UDP receiver** (`WiFi.softAP("esp-hello", ...)`), listens on
  UDP port 3333, prints every received datagram to `Serial` (visible on
  `/dev/ttyUSB0` since the S3 runs over the FTDI UART).
- **C6 = WiFi station, UDP sender**: joins `esp-hello`, then every 2s sends
  `hello world from C6` with `WiFiUDP` to the AP IP `192.168.4.1:3333`.

Verified on the S3 serial log:

```
RX from 192.168.4.2: hello world from C6
```

Learnings:

- SoftAP default subnet is `192.168.4.0/24`, gateway/IP `192.168.4.1`.
- Both cores can run WiFi **and** native USB-Serial-JTAG / UART simultaneously.
- `WiFiUDP` needs `udp.begin(local_port)` on the station side too, even just to send.
- On the C6 remember `:CDCOnBoot=cdc` if you want prints on USB (see §5).

### LED indication patterns

- Receiver (S3): 3× blink (400ms on / 200ms off) per received packet.
- Sender (C6): 2× short flash per packet.

Lesson: **the S3's "RGB" LED is actually a single orange LED.** `neopixelWrite()`
on it produced a faint flicker, not a color — once we switched to `digitalWrite`
on/off, the blink was obvious and reliable. Always confirm whether the LED is a
WS2812 or a plain GPIO LED before writing LED code (see §3). For a board with an
unknown LED, blink **all** non-USB GPIOs (a "sync" pattern) to guarantee the real
one lights up — that also keeps the send/receive cadence identical on both boards.

---

## 9. Full comms demo — UDP + TCP + HTTP + ESP-NOW + BLE, all bidirectional

One sketch (`comms/comms.ino`) flashed to both boards. Role is derived at
runtime from `ESP.getChipModel()`: S3 = softAP + BLE peripheral, C6 = station +
BLE central. Every method sends **and** receives on **both** boards, verified on
serial logs:

```
===== S3 (AP / receiver / peripheral) =====      ===== C6 (STA / sender / central) =====
[UDP]    TX -> .4.2:3334        ok               [UDP]    TX -> .4.1:3333        ok
[UDP]    RX from .4.2           ok               [UDP]    RX from .4.1           ok
[TCP]    server :7000  RX:      ok               [TCP]    server :7001  RX:      ok
[TCP]    client -> :7001  ok                    [TCP]    client -> :7000  ok
[HTTP]   server :80  GET 200    ok               [HTTP]   server :81  GET 200    ok
[ESP-NOW] TX broadcast  ok                       [ESP-NOW] TX broadcast  ok
[ESP-NOW] RX from peer  ok                       [ESP-NOW] RX from peer  ok
[BLE]    peripheral RX write    ok               [BLE]    central TX write      ok
```

Port map: UDP S3:3333 / C6:3334 · TCP S3:7000 / C6:7001 · HTTP S3:80 / C6:81 ·
BLE service 0xFFE0 (TX notify 0xFFE1, RX write 0xFFE2).

### Learnings from the full demo

1. **One sketch, two chips by runtime role detection.** `ESP.getChipModel()`
   returns `"ESP32-S3"` / `"ESP32-C6"`, so a single `.ino` picks AP-vs-STA,
   ports, and BLE role. No build-time flags needed.
2. **Wifi + BLE coexist on both chips** (BLE connect side-by-side with softAP /
   station Wi-Fi), and UDP sends need `udp.begin(localPort)` on the sender too.
3. **ESP-NOW broadcast both ways.** With `peer_addr = ff:ff:ff:ff:ff:ff` and
   `ifidx = WIFI_IF_AP` (S3) / `WIFI_IF_STA` (C6), broadcast works between an AP
   and its associated station — no need to know each other's MAC.
4. **ESP-NOW recv callback signature changed** in recent cores to
   `void cb(const esp_now_recv_info_t *info, const uint8_t *data, int len)`;
   the peer MAC is `info->src_addr`.
5. **BLE central pitfalls:**
   - Store the found device yourself — set a flag in
     `BLEAdvertisedDeviceCallbacks::onResult` (passing a device around won't work,
     and the default `BLEAdvertisedDevice` is a zero-address "not found" value).
   - `BLEClient::connect()` takes a pointer (`connect(addr)` via `BLEAddress`).
   - `registerForNotify()` now wants a plain callback or `std::function`
     `void(BLERemoteCharacteristic*, uint8_t*, size_t, bool)`.
   - **Reconnect watchdog needed:** if the peripheral reboots, the central keeps
     "writing" into a stale connection (writes silently vanish on the peer). Gate
     periodic writes on `bleClient->isConnected()` and re-scan/re-connect when it
     drops.
6. **BLE start-up timing:** the central must finish scan + subscribe before the
   peripheral starts notifying, or early notifications are lost. Give it a retry
   loop.
7. **`readStringUntil()` on a connected-but-silent TCP client blocks the loop**
   for its full timeout — set explicit short timeouts (`client.setTimeout(ms)`,
   HTTPClient `setTimeout`) so one silent client can't stall UDP/HTTP/ESP-NOW.
8. **Big sketch needs a bigger partition:** the 5-method sketch is ~1.3–1.6 MiB,
   over the default app size. Use `:PartitionScheme=huge_app` (3 MiB app).
9. **The C6 USB link's default `Serial`** — see §5; for the C6 log you must build
   with `CDCOnBoot=cdc`.
10. **Multiple FQBNs for the same sketch collide in the build cache.** Compile
    then upload per chip in sequence (S3 first), or esptool flashes the *other*
    chip's bootloader — it fails safe with
    `'comms.ino.bootloader.bin' is not an ESP32-S3 image`. (Symptom of a shared
    cache slot for the same sketch folder.)
11. **Reading `/dev/ttyUSB*` right after another process closed it can flood with
    framing-error garbage (`0x80 0x00` repeats)** and mislead you into thinking
    the chip is spamming. `stty ... raw -echo`, sleep ~1s, then capture.

### LED per-method blink codes (both boards)

Send = 1 flash; receive = method-coded flashes: **UDP=1, TCP=2, HTTP=3,
ESP-NOW=4, BLE=5** (S3 blinks its single orange LED on GPIO48; C6 pulses all its
non-USB GPIOs since its LED pin is unknown).

---

## Cheat sheet (commands that worked)

```bash
# enumerate
arduino-cli board list

# full comms demo: compile then upload per chip, in this order (avoid build-cache mixup)
arduino-cli compile --fqbn esp32:esp32:esp32s3:PartitionScheme=huge_app esp-hello-world/comms
arduino-cli upload  -p /dev/ttyUSB0 --fqbn esp32:esp32:esp32s3:PartitionScheme=huge_app esp-hello-world/comms

arduino-cli compile --fqbn esp32:esp32:esp32c6:PartitionScheme=huge_app,CDCOnBoot=cdc esp-hello-world/comms
arduino-cli upload  -p /dev/ttyACM0 --fqbn esp32:esp32:esp32c6:PartitionScheme=huge_app,CDCOnBoot=cdc esp-hello-world/comms

# read USB serial (S3 via FTDI, C6 native USB-CDC)
stty -F /dev/ttyUSB0 115200 raw -echo; sleep 1; cat /dev/ttyUSB0
stty -F /dev/ttyACM0 115200 raw -echo; sleep 1; cat /dev/ttyACM0

# get chip id
$(find ~/.arduino15/packages/esp32/tools/esptool_py -name esptool -type f) --port /dev/ttyACM0 chip-id
```