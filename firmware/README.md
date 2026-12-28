# Mizunagi firmware

Mizunagi is a USB Audio Class 2 stereo headphone DAC. The private bench build advertises 32-bit stereo PCM at 44.1, 48, 88.2, 96, 176.4, 192, 352.8, and 384 kHz over high-speed USB. At full speed the device enumerates in an idle configuration.

The default bench build enables the headphone amp during playback with a confirmed plug, valid USB power and stable DAC lock. Hardware qualification, including VBUS recovery, is pending. Use `just build -DMIZUNAGI_AMP_ENABLED=OFF` for amp-off checks.

An existing CMake cache retains the previous amp setting. Use `just build -DMIZUNAGI_AMP_ENABLED=ON` to enable headphone output in that build.

The default bench image exposes the full DAC range up to 0 dB. Playback starts at −60 dB or the current volume if quieter, then ramps to the selected level. Set `MIZUNAGI_MAX_VOLUME_CODE` to limit the maximum level.

The initial volume is 10% of the configured DAC step range, rounded to the nearest step. The USB host can override it within the configured limit. Tap Volume Up or Down for a 1 dB step. Hold either button for 400 ms after the first step to repeat every 100 ms. The Mode button switches the LEDs between a volume bar and a VU meter.

Both displays use a cubic volume scale with one LED per 10 percentage points. The volume bar follows the Linux mixer scale, where −60 dB is 10% and 0 dB is 100%. The VU meter shows the louder channel's PCM peak before DAC attenuation. A peak at one-eighth of full scale lights five LEDs.

## Build and test

Install Arm GNU Toolchain 14.2.Rel1, CMake 3.25 or newer, Ninja, Just, West, Python 3.10 or newer, and a native C++20 compiler for host tests. Add the Arm tools to `PATH` or set `ARM_GNU_ROOT` to the toolchain directory containing `bin/`.

```sh
just bootstrap
just test
just build
```

The firmware image is `build/firmware/mizunagi.bin`. The ELF and map file are in the same directory.

`just build` reports flash and RAM usage on every successful run. Flash usage is the binary image size, including boot headers and padding. RAM usage includes the reserved 8 KiB stack in DTCM, DMA buffers in OCRAM and the runtime vectors and code in ITCM. Each region has its own capacity limit.

By default, reset runs from flash and the SDK copies the USB controller, PCM, feedback and timing-critical interrupt code into the existing 32 KiB ITCM bank. Startup copies the vector table into ITCM before enabling the audio and USB peripherals. The ROM boot table remains at flash offset `0x2000`. Some paths, including setup, diagnostics and fault handling, still access flash.

Use `just build -DMIZUNAGI_ITCM=OFF` for an XIP-only comparison or recovery image. Restore ITCM with `just build -DMIZUNAGI_ITCM=ON`. For a board comparison, keep the sample rate, CDC setting and workload the same. Check cold boot, USB enumeration and the `audio timing` maxima alongside the error counters in `audio stats`. The ITCM boot and playback checks are pending on hardware.

Every build streams firmware logs from LPUART1 TX on TP6 and accepts diagnostic commands on RX at TP7. Connect a 3.3 V UART adapter's RX to TP6, TX to TP7, and ground to TP2. Open the terminal at 115200 baud, 8N1, with flow control disabled. The boot message and USB startup failures are available before USB enumeration.

Log lines show seconds since boot with millisecond precision, followed by the subsystem and severity. For example, `[    0.004] boot: [info] Mizunagi boot, headphone amp enabled`.

Use `just build -DMIZUNAGI_USB_CDC=ON` to add the **Mizunagi Diagnostics** USB serial port. Open the port with DTR asserted to receive live log messages. Use `-DMIZUNAGI_USB_CDC=OFF` to return to the default USB configuration.

### Diagnostic commands

Send one command per line over UART or USB using Enter. Replies go back to the port that received the command. Each reply line starts with `>` followed by a space, as in `> DAC off`. USB line coding is independent of the hardware UART. If an output queue fills, firmware may drop logs while command replies wait for space.

| Command | Output or action |
| --- | --- |
| `status` | Uptime, VBUS, jack confirmation, USB and playback state, DAC readiness, and amp request. |
| `dac info` | ES9018K2M chip ID and silicon revision. |
| `dac dump` | Address and value of each documented DAC register, one per line. |
| `dac lock` | DPLL lock and measured sample rate calculated with the nominal 80 MHz DAC clock. |
| `power status` | Sequencing phase and requested rail, MCLK, reset, and amp states. |
| `usb status` | Bus speed, configuration, audio alternate setting, suspend state, VBUS and selected sample rate. Counters since boot include VBUS edges, ignored startup dips, VBUS interruptions (`stops`), USB resets, resumes and LED errors. |
| `audio stats` | PCM buffer fill, underruns, overruns, malformed packets, USB errors, and stream faults. |
| `audio timing` | USB packets and intervals, frame counts, and maximum interrupt times for the current or most recent SAI run. |
| `temp` | Factory-calibrated MCU die temperature in degrees Celsius. |
| `log level debug` / `log level info` | Change log verbosity for both outputs until reboot. |
| `reboot` | Disable the amp, complete audio power-down, and restart the MCU. |

The PCM ring holds 2,048 stereo frames. Playback starts consuming PCM after three DMA blocks have queued (about 3 ms). USB feedback targets two blocks (about 2 ms). At 192 kHz the prefill is 576 frames and the target is 384 frames. At 384 kHz they are 1,152 and 768 frames respectively. Expect the instantaneous count in `audio stats` to fluctuate as DMA reads one block at a time.

For a dropout, capture the `Stream faults` line and the timing line that follows it. The first names the fault, and the second preserves the measurements before automatic recovery. Each SAI start resets `audio timing`. The error counts in `audio stats` accumulate until reboot.

- `OUT` compares packets written to the ring with elapsed 125 µs USB intervals. Allow for a packet at the sampling boundary. A growing deficit means fewer usable packets reached the ring. Check malformed packets and overruns too.
- `rx` counts frames written to the ring. `need` counts frames requested by DMA after prefill. `missing` counts individual frames unavailable at refill. During steady playback, queued frames equal `rx - need + missing`. At 192 kHz expect about 24 frames per interval.
- `rearm` measures the longest time from USB interrupt handler entry through the OUT rearm attempt for an accepted packet. It excludes time waiting for the interrupt to run. `refill` measures the longest DMA block service time including preemption. Both are in CPU cycles. At 400 MHz, 50,000 cycles equal one USB interval and 400,000 cycles equal 1 ms.

The DAC commands return `DAC off` at idle. For live DAC readings, start high-speed playback first. At full speed, the diagnostics are available and the DAC remains off.

The firmware checks the DAC mute bits and both attenuation registers after writes. At info level it logs the DPLL bandwidth register, mute changes and attenuation codes 120, 60 and 0. On lock loss during playback, the error log reports GPIO2 and DAC status at shutdown. When a falling edge was captured, it also reports the audio PLL, SAI, FIFO, DMA and VBUS state at that edge.

### USB HID controls

**Mizunagi Controls** enumerates at both USB speeds. The vendor-defined collection uses usage page `0xFF31` and usage `0x01`. Send a two-byte HID Feature report with report ID `0x01` followed by the command byte.

| Feature report bytes | Action |
| --- | --- |
| `01 01` | Shut down audio and reboot into Mizunagi. |
| `01 02` | Shut down audio and enter the RT1011 ROM downloader. |

## Flash via ROM USB

Connect one target board and run `just flash`. The flasher asks running Mizunagi firmware to enter the ROM downloader over HID. If the board is already in the ROM downloader or the RAM flashloader, flashing starts at that stage.

`just flash` builds the firmware with the current CMake settings. The first run uses Python's `venv` and `pip` to install NXP SPSDK and HIDAPI under `build/`, fetches the pinned SDK if needed, and builds and packages the RT1010 RAM flashloader. Later runs reuse the installation and build incrementally.

```sh
just flash
```

On Linux, grant your user access to the running firmware's `hidraw` device and to the NXP devices `1fc9:0145` and `15a2:0073`. For the default bench image, add the following rule to `/etc/udev/rules.d/70-mizunagi.rules`, reload the udev rules, and reconnect the board. Use your configured VID and PID for a custom image. [HIDAPI rules](https://github.com/libusb/hidapi/blob/master/udev/69-hid.rules) · [NXP Linux USB setup](https://spsdk.readthedocs.io/en/stable/examples/_knowledge_base/installation_guide.html#usb-under-linux)

```udev
KERNEL=="hidraw*", SUBSYSTEM=="hidraw", ATTRS{idVendor}=="1209", ATTRS{idProduct}=="0001", ATTRS{manufacturer}=="Mizunagi", TAG+="uaccess"
```

For older firmware or manual recovery, hold Boot, press and release Reset, and keep Boot held until reset releases. Then run `just flash`.

Release Boot before flashing. Once the readback matches the image, the script requests a reset through the RAM flashloader so the board boots from flash.

To use your own RT1010 flashloader and SPSDK tools on `PATH`, run `just flash /path/to/ivt_flashloader.bin`. Pass a firmware image as the second argument to flash that file.

See `AGENTS.md` for [build options](AGENTS.md#build-configuration), the [board reference](AGENTS.md#board-requirements), and the [hardware qualification checklist](AGENTS.md#hardware-qualification-pending).
