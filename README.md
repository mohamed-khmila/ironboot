# ironboot

**A secure, power-fail-safe bootloader for STM32F4 microcontrollers: it boots only Ed25519-signed firmware, installs updates through an A/B/backup slot scheme, refuses downgrades, and reverts automatically when a new image fails to prove itself. It is written bare-metal in about 15 KB, and every claim is backed by a test that runs in CI.**

[![CI](https://github.com/mohamed-khmila/ironboot/actions/workflows/ci.yml/badge.svg)](https://github.com/mohamed-khmila/ironboot/actions/workflows/ci.yml)
![C11](https://img.shields.io/badge/C-11-blue)
![Cortex-M4](https://img.shields.io/badge/target-Cortex--M4%20%2F%20STM32F4-informational)
![Coverage](https://img.shields.io/badge/line%20coverage-93%25-brightgreen)
![License](https://img.shields.io/badge/license-MIT-lightgrey)

```
ironboot: secure boot for STM32F4
ironboot: state CONFIRMED (attempt 0), last event none, rollback floor 0
ironboot: image v1.0.0+42 verified (Ed25519, SHA-512), counter 1, 3144 bytes
ironboot: jumping to application
app: hello from firmware v1.0.0+42
```
*The real bootloader binary booting a signed application on an emulated Cortex-M4 (QEMU), captured from the CI run.*

This repository is one part of a small end-to-end IoT system:

| Repository | Layer | What it does |
|---|---|---|
| [vibesentinel](https://github.com/mohamed-khmila/vibesentinel) | Sensor node (ESP32, FreeRTOS, C) | Listens to vibration, runs a TinyML model on the device, publishes health over MQTT |
| **ironboot** (this one) | Bootloader (STM32, bare-metal C) | Verifies signed firmware and updates without bricking, even if power fails mid-update |
| [sentinel-gateway](https://github.com/mohamed-khmila/sentinel-gateway) | Edge gateway (Python, asyncio) | Collects what the fleet says, raises alerts, rolls out firmware in waves that halt on their own |

---

## Contents

1. [Why a bootloader is a security product](#1-why-a-bootloader-is-a-security-product)
2. [Threat model](#2-threat-model)
3. [Architecture](#3-architecture)
4. [The signed image format](#4-the-signed-image-format)
5. [Updating without ever bricking: the journal and the state machine](#5-updating-without-ever-bricking)
6. [How it is tested](#6-how-it-is-tested)
7. [Getting started](#7-getting-started)
8. [Design decisions and trade-offs](#8-design-decisions-and-trade-offs)
9. [Limitations and future work](#9-limitations-and-future-work)
10. [Repository layout](#10-repository-layout)

---

## 1. Why a bootloader is a security product

The bootloader is the first code a microcontroller runs after reset and the only code that decides what runs next. If it accepts any image, an attacker who reaches the update channel once (a compromised server, a spoofed Wi-Fi network, a technician's infected laptop) owns every device permanently. If it handles power loss carelessly, an ordinary brown-out in the middle of an update turns a working product into a brick that someone has to drive out and reflash.

ironboot is a small but complete answer to both problems, scoped like a real product would scope it:

- **Authenticity.** Only images signed by a trusted Ed25519 key are executed. A one-bit change anywhere in the image, header or signature is detected.
- **Freshness.** A monotonic *security counter* stops an attacker from installing an older, validly signed but vulnerable image (a rollback attack).
- **Availability.** An update can be interrupted by a power cut at *any* instant, even twice in a row, and the device still boots a complete, valid image. A new image that hangs or crashes is reverted automatically.
- **Small trusted computing base.** About 15 KB of code: hand-written register access instead of a vendor HAL, and one small audited crypto library (Monocypher).

## 2. Threat model

| Attacker capability | Example | Mitigation in ironboot |
|---|---|---|
| Write arbitrary bytes to the update slot | compromised update server, man-in-the-middle on OTA | Ed25519 signature over the header, SHA-512 of the payload inside the header |
| Replay an old, genuinely signed image | downgrade to a version with a known vulnerability | security counter checked against a floor that rises when an image is *confirmed* |
| Corrupt flash accidentally | interrupted programming, bit rot, cosmic rays | CRC-protected journal, read-back verification, restore from backup slot |
| Ship a buggy but properly signed image | the release passed review but crashes on some boards | trial boots: the image must call `ib_confirm()`, otherwise reverted after 3 boots |
| Cut power at the worst moment | brown-out, user unplugs during update | idempotent steps plus an append-only journal (section 5) |
| Read or write flash with a debugger | physical access to SWD pins | **out of scope** here: handled by the chip's readout protection (RDP level 2) and write protection of the bootloader sectors in a production configuration |
| Steal the signing key | — | out of scope for the device; the key should live in an HSM or KMS. Two trusted keys are supported so that a key can be rotated |

## 3. Architecture

```mermaid
flowchart TB
    subgraph Portable["core/ : portable C11, no hardware dependency"]
        IMG["image.c<br/>header parsing,<br/>Ed25519 + SHA-512"]
        JRN["journal.c<br/>append-only,<br/>CRC-protected state"]
        BOOT["boot.c<br/>state machine,<br/>slot copy"]
        MC[("Monocypher 4.0.2<br/>(vendored, audited)")]
        BOOT --> IMG --> MC
        BOOT --> JRN
    end
    IF{{"ib_flash_t<br/>read / program / erase"}}
    BOOT --> IF
    IF --> HW["port/stm32f4<br/>register-level flash driver,<br/>startup, jump to app"]
    IF --> SIM["host/sim<br/>NOR flash simulator<br/>with power-cut injection"]
    HW --> CHIP["STM32F4 / QEMU Cortex-M4"]
    SIM --> TESTS["unit tests, torture test,<br/>mutation testing"]
```

The whole design rests on one seam: the boot logic talks to flash only through a four-function interface, `ib_flash_t`. On the device it is backed by a ~130-line register-level driver for the STM32F4 flash controller; on a PC it is backed by a simulator that enforces NOR-flash physics and can cut the power at any chosen operation. The *same* compiled logic runs in both worlds, which is what makes the power-failure test results meaningful for the hardware.

### Flash map (STM32F405 / F411, 512 KB)

| Address | Sector(s) | Size | Content |
|---|---|---:|---|
| `0x0800_0000` | 0–2 | 48 KB | ironboot (uses ~15 KB) |
| `0x0800_C000` | 3 | 16 KB | journal A |
| `0x0801_0000` | 4 | 64 KB | journal B (first 16 KB used) |
| `0x0802_0000` | 5 | 128 KB | **PRIMARY** slot: the image that executes |
| `0x0804_0000` | 6 | 128 KB | **SECONDARY** slot: where the application stages an update |
| `0x0806_0000` | 7 | 128 KB | **BACKUP** slot: the previous image, for revert |

Each slot begins with a 512-byte header; the application's vector table follows at `slot + 0x200`. Why 512 and not 256? The Cortex-M4 requires the vector table to be aligned to its size rounded up to a power of two, and the STM32F4's 98-entry table is 392 bytes, hence 512.

## 4. The signed image format

```
 0x000 ┌──────────────────────────────┐ ─┐
       │ magic "IRNB", header version │  │
       │ image size, flags            │  │
       │ version 1.4.0+27             │  │  signed region (256 B)
       │ security counter             │  │
       │ key id (8 B)                 │  │
       │ SHA-512 of payload (64 B)    │  │
 0x100 ├──────────────────────────────┤ ─┘
       │ Ed25519 signature (64 B)     │
 0x140 │ padding                      │
 0x200 ├──────────────────────────────┤
       │ payload: vector table + code │
       └──────────────────────────────┘
```

The signature covers the header and the header contains the hash of the payload, so a single 64-byte signature authenticates the entire image. Verification is ordered from cheapest to most expensive, so garbage is rejected in microseconds and only plausible images pay for the SHA-512 over up to 128 KB:

1. magic, header version and size, payload size not larger than the slot (this also stops the hash loop from reading past the slot);
2. key lookup by `key_id` among the compiled-in trusted keys;
3. Ed25519 signature over the 256-byte signed region;
4. security counter compared with the floor, and only *after* the signature check, because an unauthenticated counter means nothing;
5. SHA-512 of the payload compared in constant time.

`tools/ironsign.py` (Python, `cryptography` package) creates keys, exports the trusted-key table as C, signs binaries and inspects images. A test checks that the Python-generated key table matches what Monocypher derives in C from the same seed, so the two implementations cannot drift apart.

## 5. Updating without ever bricking

### 5.1 The journal

An update moves up to 384 KB of flash through three erase-and-copy steps, each lasting seconds. After a power cut the bootloader must know exactly how far it got, without trusting anything half-written. ironboot keeps its state in a tiny append-only log, in the spirit of a database write-ahead log:

- The state is a **32-byte record with a CRC-32**. Records are only ever *appended* into erased flash, never modified in place, so a torn write yields a record whose CRC fails; it is ignored, and the previous record remains authoritative.
- Records carry a **sequence number**; the current state is the valid record with the highest one.
- Two sectors are used **ping-pong**. When the active one is full, the other (holding only older records) is erased and the current state is rewritten there. At no instant does zero valid copies of the state exist.

To give an example, 16 KB divided by 32-byte records gives 512 records per sector. A normal boot writes nothing at all, and an update writes about five records, so a sector erase happens roughly once every hundred updates, which is negligible against the STM32F4's 10 000-cycle endurance.

### 5.2 The state machine

```mermaid
stateDiagram-v2
    [*] --> CONFIRMED
    CONFIRMED --> PENDING: app calls ib_request_update()
    PENDING --> CONFIRMED: secondary fails verification (event rejected)
    PENDING --> BACKUP: secondary verified
    BACKUP --> INSTALL: PRIMARY copied to BACKUP
    INSTALL --> TRIAL: SECONDARY copied to PRIMARY
    TRIAL --> TRIAL: boot counted, image runs
    TRIAL --> CONFIRMED: app calls ib_confirm() (event installed, floor raised)
    TRIAL --> REVERT: 3 boots without confirm
    REVERT --> CONFIRMED: BACKUP copied to PRIMARY (event reverted)
    CONFIRMED --> REVERT: PRIMARY corrupt, BACKUP valid
```

The key property is that **every step that writes flash is idempotent**: it reads only from a slot that it does not modify, and its state is recorded before it starts and after it ends. If power fails mid-step, the next boot sees the same state and simply redoes the whole step from the beginning.

| Step | Reads | Writes | Why redoing it is safe |
|---|---|---|---|
| BACKUP | PRIMARY | BACKUP | PRIMARY is untouched until INSTALL |
| INSTALL | SECONDARY | PRIMARY | the bootloader never writes SECONDARY |
| REVERT | BACKUP | PRIMARY | BACKUP is untouched once BACKUP has completed |

Two further details matter. First, in TRIAL the boot attempt is recorded *before* jumping to the image, so an image that hangs or resets still uses up one of its three chances. Second, the anti-rollback floor rises only when the application confirms; an image that is reverted never raised it, so the revert target is still acceptable.

### 5.3 What the application does

```c
const ib_config_t cfg = ib_default_config();
ib_record_t st;
ib_get_state(flash, &cfg, &st);
if (st.state == IB_ST_TRIAL && my_self_test_passes()) {
    ib_confirm(flash, &cfg);            /* new image accepted for good */
}
/* ...later, after downloading a signed image into SECONDARY: */
ib_request_update(flash, &cfg);
NVIC_SystemReset();
```

## 6. How it is tested

A bootloader cannot be tested only on the happy path, because its whole reason to exist is the unhappy path. ironboot is tested at four levels, all in CI.

### 6.1 Unit and scenario tests

`host/tests/` contains 27 test cases with more than 600 checks: the CRC-32 check value, journal compaction and torn records, bit rot falling back to the previous record, every byte of the signed header being protected, payload bit flips, foreign keys, rotation keys, downgrade attempts, revert after unconfirmed boots, restoring a corrupt primary from backup, and recovery mode when nothing is valid. All of it runs under AddressSanitizer and UndefinedBehaviorSanitizer. Line coverage of `core/` is 93 % and function coverage 100 %.

### 6.2 Power-failure torture test

The simulator counts flash operations. For a full update (and separately for a revert) the test first counts the operations N, then replays the scenario N times, cutting the power at operation 0, 1, 2, ... N-1. An interrupted program leaves a prefix of the data of varying length (a torn write); an interrupted erase leaves a random-length erased prefix followed by random garbage, the worst case of what the silicon can do. After each cut the device is "powered on" again and must satisfy the invariants:

1. it boots, and boots PRIMARY;
2. PRIMARY is byte-for-byte either the old image or the new one, never a mixture;
3. the update is not lost: after the application confirms, the device runs the new image in CONFIRMED state (or, for the revert scenario, the old image with event `reverted`).

A second pass injects a **second power cut during the recovery boot**, because real brown-outs come in bursts.

| Scenario | Cut points tested | Failures |
|---|---:|---:|
| Install + confirm, single cut | 227 | 0 |
| Automatic revert, single cut | 99 | 0 |
| Install, two cuts (k, j) | 1 520 | 0 |

### 6.3 Mutation testing: testing the tests

A green test suite proves little if it would also be green with the bug present. `tools/mutation_check.sh` deliberately breaks the bootloader in six meaningful ways, each in a scratch copy, and requires the suite to fail every time:

| Injected bug | Caught by |
|---|---|
| journal ignores the CRC (accepts torn records) | power-failure torture test |
| journal picks the oldest record instead of the newest | journal and boot tests |
| update skips the backup copy | revert scenario |
| a trial image is never reverted | revert scenario |
| anti-rollback check removed | downgrade test, image tests |
| payload hash not compared | bit-flip tests |

An honest note on how this came about: in its first version the power-cut model always tore writes exactly in half. The mutation "journal ignores the CRC" then *survived*, because half of a 32-byte record happened to contain every field that mattered. Making the tear length vary with the cut point, and making interrupted erases leave garbage, is what made the torture test able to see that bug. That episode is the best argument for mutation testing in this repository.

### 6.4 Booting the real binary on an emulated Cortex-M4

CI cross-compiles the bootloader and a demo application with `arm-none-eabi-gcc`, signs the application with `ironsign.py`, composes a full flash image, and boots it in QEMU's `netduinoplus2` machine (an STM32F405, which shares the F411's flash geometry), with console output over ARM semihosting:

| Scenario | Expected outcome |
|---|---|
| valid image | verified, jumps, application prints its version |
| image signed with the rotation key | accepted |
| one bit flipped in the payload | `payload hash mismatch`, recovery mode |
| one bit flipped in the signed header | `bad signature or untrusted key`, recovery mode |
| image signed with an unknown key | `bad signature or untrusted key`, recovery mode |
| empty flash | `no image / malformed header`, recovery mode |
| corrupt primary, valid backup | restore needs a flash write; QEMU does not emulate the flash controller, so the read-back check fails and the bootloader **fails closed** |

The last row is a nice side effect: it shows on a real binary that a write which cannot be verified never results in executing unverified code.

## 7. Getting started

### Host tests (no hardware)

```bash
cmake -S host -B build-host -DIB_SANITIZE=ON
cmake --build build-host -j
ctest --test-dir build-host --output-on-failure    # includes the torture test (~15 s)
./tools/mutation_check.sh                          # ~30 s
```

### Firmware

```bash
sudo apt install gcc-arm-none-eabi libnewlib-arm-none-eabi qemu-system-arm
pip install cryptography

# QEMU build (semihosting console) and the emulated boot scenarios
cmake -S port -B build-arm -DCMAKE_TOOLCHAIN_FILE=$PWD/port/arm-none-eabi.cmake -DIB_CONSOLE=semihost
cmake --build build-arm
./tools/qemu_test.sh build-arm

# Hardware build (USART2 on PA2 at 115200 baud, e.g. Nucleo-F411RE)
cmake -S port -B build-arm-hw -DCMAKE_TOOLCHAIN_FILE=$PWD/port/arm-none-eabi.cmake
cmake --build build-arm-hw
python3 tools/ironsign.py sign --key keys/dev_signing_key.pem --version 1.0.0 --counter 1 \
    build-arm-hw/demo_app.bin -o app.signed.bin
python3 tools/make_flash.py --boot build-arm-hw/ironboot.bin --primary app.signed.bin -o flash.bin
st-flash write flash.bin 0x08000000
```

### Footprint (arm-none-eabi-gcc 13.2, `-Os`)

| Image | Flash | Static RAM |
|---|---:|---:|
| ironboot (bootloader) | 15.1 KB of 48 KB | 24 B (plus stack) |
| demo application | 3.2 KB | 24 B |

## 8. Design decisions and trade-offs

- **Copy-based A/B with a backup slot rather than swap-in-place.** Swapping two slots sector by sector through a scratch area (as MCUboot's swap mode does) saves one slot of flash but needs many more journal states and erase cycles. With three equal 128 KB sectors available on the F4, the copy design is simpler to reason about and to prove safe, and simplicity is a security property.
- **Ed25519 rather than ECDSA P-256.** Deterministic signatures (no nonce to get wrong at signing time), fast verification, small keys, and a compact constant-time implementation. Where a hardware accelerator or a certification requirement mandates P-256, `image.c` is the only file that changes.
- **Monocypher rather than home-made crypto.** The only third-party code in the bootloader, vendored unmodified with its licence, audited in 2020, and small enough to review.
- **No vendor HAL.** About a dozen registers are needed; writing them out from the reference manual keeps the bootloader small and makes every hardware access visible in review.
- **The floor rises at confirmation, not at installation.** Raising it at installation would make a revert to the previous image impossible, turning a recoverable bad update into a brick.
- **Zero writes on a normal boot.** The journal is not even initialized until the first state change, so years of daily power cycles cost no flash endurance.

## 9. Limitations and future work

- **Hardware protections are not configured.** A production build should enable readout protection, write-protect sectors 0–2 with option bytes, and store the security counter in OTP or a protected area rather than in the journal.
- **The trusted keys are compiled in.** Revoking a key requires a bootloader update; a production design would add a signed key-revocation list.
- **QEMU does not emulate the STM32 flash controller**, so the update path is exercised on the host simulator, and the QEMU tests cover verification and hand-over. Running the torture test against real hardware with a relay-controlled power supply is a natural next step.
- **No recovery loader.** In recovery mode the demo stops; a product would start a serial or USB DFU loader that also accepts only signed images.
- **No image encryption.** Images are authenticated, not confidential. AES-CTR with a device key would protect intellectual property in transit.

## 10. Repository layout

```
ironboot/
├── core/                  portable boot logic (C11)
│   ├── include/ib/        flash.h, image.h, journal.h, boot.h, layout.h
│   └── src/               image.c, journal.c, boot.c, keys_dev.c (generated)
├── port/                  STM32F4 target: register defs, startup, flash driver,
│   └── stm32f4/           console, bootloader main, linker scripts
├── app/                   demo application that confirms itself
├── host/                  flash simulator, unit tests, power-failure torture test
├── tools/                 ironsign.py, make_flash.py, qemu_test.sh, mutation_check.sh
├── keys/                  DEVELOPMENT keys (deliberately public, see keys/README.md)
├── third_party/monocypher vendored crypto, unmodified
└── .github/workflows/     CI: sanitizers, torture, mutation, coverage, cppcheck, QEMU
```

## License

MIT for ironboot, see [LICENSE](LICENSE). Monocypher is BSD-2-Clause or CC0, see [third_party/monocypher](third_party/monocypher/).
