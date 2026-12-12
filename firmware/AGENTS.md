# Mizunagi firmware development

The application uses C++20. Use CMake with Ninja for builds, Just for development commands, and West for the pinned MCUXpresso SDK workspace. V1 targets signed stereo PCM with 32 valid bits at 44.1, 48, 88.2, 96, 176.4, 192, 352.8, and 384 kHz over high-speed USB Audio Class 2. DSP is a later milestone.

## Commits

Use a single Conventional Commit subject such as `feat: add USB audio feedback`. Leave the commit body empty. Commit each coherent, independently verified milestone as soon as its checks pass. Check the staged paths before committing. Keep the local `Mizunagi_Firmware_Datasheet.md` out of Git, along with generated images, build directories, and dependency checkouts. Record board checks as pending until measured on an assembled board.

## Board requirements

MIMXRT1011DAE5A with 128 KiB FlexRAM, 2 MiB external boot flash, and an ES9018K2M DAC. Mizunagi is a bus-powered USB 2.0 high-speed device with stereo headphone output. The playback target is stereo PCM up to 32-bit / 384 kHz. Advertise each format after validating it on hardware.

### Pin configuration

Pin numbers refer to the MCU package. GPIO entries use ALT5 and GPIO1 with default IOMUXC GPR26 routing. Set output latches before enabling the drivers. Leave internal pulls disabled on externally biased control and detect signals.

| Signal | MCU pad (pin) | GPIO1 bit or mux | Firmware behavior |
| --- | --- | --- | --- |
| `HP_AMP_REQ` | GPIO_AD_06 (52) | 20 | Output, start low. High requests amp enable after hardware qualification. Low disables the amp. |
| `HP_DET` | GPIO_AD_07 (51) | 21 | Input with external pull-up. Confirm the inserted level on the assembled board before enabling playback. |
| `8V_EN` | GPIO_AD_00 (60) | 14 | Output, start low. High powers both analog rails. |
| `DAC_AVDD_EN` | GPIO_11 (1) | 11 | Output, start low. High powers DAC AVCC and the 80 MHz oscillator. |
| `DAC_DVDD_EN` | GPIO_05 (8) | 5 | Output, start low. High powers the DAC's external 1.3 V core rail. Required at every rate with the fitted 80 MHz clock. |
| `DAC_MCLK_EN` | GPIO_AD_05 (55) | 19 | Output, start low. Intended active-high oscillator enable. Verify polarity and disabled behavior at bring-up. |
| `DAC_RESET_N` | GPIO_03 (10) | 3 | Output, start low. Low holds the DAC in reset or standby. |
| `DAC_SCL` | GPIO_02 (11) | LPI2C1_SCL ALT3, daisy 3 | Open drain, external pull-up, SION enabled. |
| `DAC_SDA` | GPIO_01 (12) | LPI2C1_SDA ALT3, daisy 3 | Open drain, external pull-up, SION enabled. |
| I²S BCLK | GPIO_06 (6) | SAI1_TX_BCLK ALT0 | SAI clock output. Hold low as GPIO while stopped. |
| I²S LRCK | GPIO_07 (5) | SAI1_TX_SYNC ALT0 | SAI frame clock output. Hold low as GPIO while stopped. |
| I²S data | GPIO_04 (9) | SAI1_TX_DATA00 ALT0 | SAI TX lane 0. Hold low as GPIO while stopped. |
| `DAC_GPIO1` | GPIO_08 (4) | 8 | Input, active-high automute status by default. Leave the MCU SAI MCLK mux disabled on this pad. |
| `DAC_GPIO2` | GPIO_00 (13) | 0 | Input, active-high DPLL lock by default. |
| Volume up | GPIO_AD_04 (56) | 18 | Active-low input. |
| Volume down | GPIO_AD_03 (57) | 17 | Active-low input. |
| Function button | GPIO_AD_02 (58) | 16 | Active-low input. |
| `RGB_DATA` | GPIO_AD_01 (59) | 15 | Inverted at the LED input. Drive high when idle. |

Use USB_OTG1's dedicated PHY pins. The DAC uses its own 80 MHz MCLK. The MCU uses a 24 MHz reference for its clocks. Use the internal low-speed clock if a 32.768 kHz clock is needed. Leave boot and debug straps in their hardware defaults.

### Playback lifecycle

Give one task ownership of audio GPIOs, DAC I²C, and SAI. USB and jack events update its requested state. Recheck that state before enabling or unmuting the amp. Playback requires a configured stream, a confirmed plug, and stable DAC lock. USB can enumerate with the audio path off.

#### Start or wake

1. Drive the audio power, clock, amp request, and DAC reset outputs low. Hold the I²S pins low, release the I²C bus, and configure DAC status pins as inputs.
2. Raise `DAC_AVDD_EN`, wait for AVCC, raise `DAC_DVDD_EN`, and wait for DVDD. Raise `DAC_MCLK_EN`. Keep reset asserted until both rails and MCLK have been stable for at least **1 ms**.
3. Raise `8V_EN` and wait for both analog rails and the I/V stage to settle. Keep `HP_AMP_REQ` low. Firmware has no rail-ready or amp-enable readback.
4. Release `DAC_RESET_N`. Check the DAC ID with bounded I²C retries, select 32-bit I²S, set both soft mutes, and write both volume registers. Prime SAI with zeros and start its clocks.
5. Wait for stable DPLL lock and the DAC output-bias ramp. On a cold start, time the ramp from reset release. If the bias was ramped to ground on a warm transition, set `0x0E[7]` and wait for the ramp again.
6. Recheck USB, jack, and lock. Raise `HP_AMP_REQ`, wait for amp enable and output settling, then clear soft mute and ramp up from the startup attenuation.

#### Stop, restart, and faults

1. For a normal stop, fade or soft-mute while PCM clocks are running, then feed zeros. For plug removal, lock loss, I²C failure, sustained underrun, or USB suspend/reset/disconnect, **drop `HP_AMP_REQ` immediately**. Perform the remaining steps while power and clocks permit.
2. Drive `HP_AMP_REQ` low and wait for the amp output to settle. For a normal idle transition, the rails can stay on through the optional idle retention period. To power down, clear `0x0E[7]` and keep MCLK, DAC rails, and analog rails on until the bias ramp to ground finishes. Keep SAI sending zeros if available.
3. Assert DAC reset. Stop SAI, return its pins to low GPIO, and lower `DAC_MCLK_EN`. The DAC standby target is MCLK stopped low. Lower `DAC_DVDD_EN`, wait the rail-off guard, then lower `DAC_AVDD_EN` and finally `8V_EN`.
4. If the stream returns after any rail is switched off, finish shutdown and wait the minimum off time before restarting. On a warm format change, leave the rails powered, mute and disable the amp, stop SAI/eDMA, flush audio and feedback state, retune, restart with zeros, and requalify lock before unmuting.

A VBUS sag can disable the amp in hardware while the MCU is still running. It can re-enable on recovery if the request stays high. Clear the request on USB/VBUS loss and run normal qualification before raising it again. Treat cable-pull shutdown as best effort. Keep the amp off in alt setting 0, with no plug, and during bootloader entry. Reinitialize the DAC after every hardware reset. If using the MCU watchdog, verify its reset restores the audio outputs to their externally biased off states.

#### Initial timing constants

These are bring-up defaults. Verify rail, clock, and amp guards on the assembled board.

| Interval | Initial setting |
| --- | --- |
| AVCC enable → DVDD enable | 5 ms |
| DVDD enable → MCLK enable | 5 ms |
| MCLK enable → DAC reset release | 11 ms, including the required 1 ms after supplies and clock stabilize |
| Analog rail enable → DAC reset release | 25 ms |
| DAC ID response after reset release | 25 ms deadline |
| DPLL lock | 250 ms deadline, with 10 ms continuously locked |
| DAC bias ramp | 120 ms guard for the default ~105 ms ramp at 80 MHz |
| Amp request high → unmute | 35 ms, including the hardware enable delay of up to 28 ms |
| Amp request low → next power-down step | 5 ms |
| DVDD off → AVCC off | 5 ms |
| Fully off → cold restart | 100 ms minimum |
| Button or plug insertion debounce | 20 ms. Drop the amp request immediately on a removal edge. |
| Normal playback idle retention | Optional 500 ms before powering down. Keep the amp off during retention. |

### DAC control

Use **LPI2C1**, 7-bit address **`0x48`**, and 8-bit register indices. Start at 100 kHz. Use 400 kHz only after confirming rise times of 300 ns or less. Leave the bus released while the DAC is held in reset. Preserve reserved bits.

| Register | Firmware use |
| --- | --- |
| `0x01` | Write `0x80` for explicit 32-bit Philips I²S with input auto-detect disabled. |
| `0x07[1:0]` | Set both bits to soft-mute, clear both to unmute. Preserve the other bits. |
| `0x08` | Default `0x10` selects automute status on GPIO1 and DPLL lock on GPIO2. |
| `0x0E[7]` | Set for operating bias, clear to ramp outputs to ground. Default register value is `0x8A`. The ramp takes `4096 × 2^(n + 1) / MCLK` seconds, where `n = 0x0E[4:0]`. |
| `0x0F–0x10` | Left and right attenuation. Start at `0x78` (−60 dB). Each step adds 0.5 dB of attenuation, from `0x00` (0 dB) to `0xFF` (−127.5 dB). |
| `0x40` | Read-only status. `(value & 0x1C) == 0x10` identifies the DAC. Bit 0 is DPLL lock, bit 1 is automute status. |

Leave other registers at reset defaults for initial PCM playback. Keep audio soft mute and the DC bias ramp under separate control. Use DAC attenuation or digital gain for volume. The analog gain is fixed. Set the maximum volume from dummy-load measurements.

### PCM and USB streaming

- Configure SAI1 TX as clock provider. Send signed, MSB-first Philips I²S with two 32-bit slots per frame. LRCK is low for left and transitions one BCLK before the MSB. The DAC samples on rising BCLK. Align narrower samples to the MSB and zero-fill unused low bits.
- Generate exact `BCLK = 64 × Fs` using Audio PLL (PLL4) and the SAI1 dividers. Candidate PLL rates are 722.5344 and 786.432 MHz for the 44.1 and 48 kHz families. Divide each by 8 for the SAI1 root and by a further 4 for the top rate in each family. Stop SAI before changing dividers. Keep DAC MCLK running during a warm rate change.
- At 384 kHz, BCLK is 24.576 MHz. Verify BCLK duty and DAC input timing at 352.8 and 384 kHz before advertising either rate. The DAC requires 4.1 ns setup and 2 ns hold at rising BCLK.
- Use UAC2 asynchronous isochronous OUT with explicit feedback based on actual SAI consumption relative to USB timing. Provide a zero-bandwidth alternate setting. At high speed with a 125 µs interval, 384 kHz stereo in 32-bit subslots takes 384 B per interval nominally. Allow at least 392 B for one additional sample pair. Keep high-rate playback high-speed only and advertise only a separately validated full-speed profile.
- Use SAI TX eDMA with bounded ring or ping-pong buffers. Feed zeros during startup and underruns. At the top rate, 1 ms of stereo PCM takes 3,072 B before USB staging. Place USB and eDMA buffers in system-bus-accessible RAM. Use non-cacheable buffers or explicit cache maintenance with 32-byte Cortex-M7 cache lines. Reset buffer and feedback state on stream changes.
- Set the USB bus-powered descriptor from measured current and the applicable supply budget. Firmware has no CC current-advertisement input or PD negotiation. Include LEDs and amp load in the current budget. Check configured, unconfigured, and suspended draw, since a black LED frame still leaves LED idle current.

### Flash and recovery

The GD25Q16CEIGR is on FlexSPI A/SS0. Use the following ALT0 pad mapping.

| FlexSPI signal | Pad |
| --- | --- |
| A SS0_B | GPIO_SD_06 |
| A SCLK | GPIO_SD_10 |
| A DATA0 / DATA1 | GPIO_SD_09 / GPIO_SD_07 |
| A DATA2 / DATA3 | GPIO_SD_08 / GPIO_SD_11 |

- **Normal boot** uses BOOT_MODE `10`. For **ROM download** (`01`), hold Boot, press and release Reset, then keep Boot held until reset releases. Reset release is about 126 ms nominal after power is stable and Reset is released. ROM USB HID is `1FC9:0145` with default fuse settings. Use a RAM flashloader to program external NOR via ROM, or an external-NOR flash algorithm over SWD. Keep fuse defaults for initial development.
- **Debug** uses SWDIO on TP3 and SWCLK on TP4. TP1 is the 3.3 V reference and TP2 is GND. ROM UART is 3.3 V LPUART1 on TP6 TX and TP7 RX, GPIO_10 and GPIO_09 ALT0 with the SDK pin selections (daisy 1).
- **Image layout** uses XIP base `0x60000000`, FlexSPI Configuration Block at flash offset `0x400`, and IVT at `0x1000`. Flash size is 2 MiB with 24-bit addresses, 4 KiB erase sectors, and 256-byte program pages. JEDEC ID is `C8 40 15`. Start with a conservative single-pad read such as `0x03` at 30 MHz or below and internal sample-clock loopback.
- **Quad mode** requires QE, bit 1 of status byte 2. Read status bytes using `0x05` and `0x35`, send `0x06` (WREN), then write **both** bytes using `0x01`, preserving writable protection bits and setting QE. Poll WIP with a timeout. Read back and verify after a full power cycle. A one-byte status write clears QE on this flash.
- **In-application flash writes** run from RAM. Prevent XIP instruction and data accesses, including interrupt and DMA accesses, while flash is busy. Respect page and sector boundaries and make persistent updates recoverable after power loss.

### Buttons, jack, and LEDs

Configure the three runtime buttons as active-low inputs early. Verify the volume-up button held through reset, since its pad can briefly drive high during reset. Boot and Reset are separate hardware buttons.

`HP_DET` reads high with the jack switch open and low when it closes to ground. Confirm which level means inserted on the fitted jack, and keep the amp off until that is known. Debounce insertion and use the removal edge to disable the amp.

For the ten SK6805-EC20 LEDs, send 24 bits per LED in **GRB**, MSB first, near 800 kbit/s. Begin with a black frame. The chain follows the LED row left to right with the component side facing you and the LED row at the top. Timing below is at the LED input, so invert it at the MCU pin.

| Symbol | LED input high | LED input low |
| --- | --- | --- |
| 0 | 0.2–0.4 µs | ≥0.7 µs |
| 1 | ≥0.7 µs | ≥0.2 µs |
| Latch | — | ≥200 µs |

Start with a 1.25 µs symbol and verify pulse widths at the first LED. Use a timing method that tolerates USB and audio interrupts. Limit brightness using the measured USB current budget.

### Firmware bring-up

- Confirm oscillator enable and startup, both analog rails, and DAC reset timing. Check amp enable/disable and recovery across short VBUS dips.
- Confirm jack polarity, left/right routing, output DC offset, and pop levels on a dummy load during start, stop, unplug, and quick reconnect. Measure the safe output limit at supported impedances.
- Check I²S timing and stereo output at each advertised rate, plus USB feedback and underruns while updating LEDs. Exercise format changes and suspend/resume.

Chip references for implementation details are the i.MX RT1010 reference manual and SDK pin mux definitions, ES9018K2M Rev. 3.7, and GD25Q16C Rev. 3.2.
