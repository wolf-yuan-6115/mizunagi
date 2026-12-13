# Mizunagi board

Four-layer PCB for the Mizunagi USB-C headphone DAC.

- `mizunagi.kicad_pro`
- `mizunagi.kicad_sch`
- `mizunagi.kicad_pcb`

[Open the board in KiCanvas](https://kicanvas.org/?repo=https%3A%2F%2Fgithub.com%2Fwolf-yuan-6115%2Fmizunagi%2Ftree%2Fmain%2Fboard).

## Circuit overview

- USB-C supplies 5 V and carries USB 2.0 audio to the NXP MIMXRT1011. The MCU boots from external FlexSPI NOR flash.
- The ES9018K2M receives I²S from the MCU. Two OPA1612s convert the differential DAC currents to voltages, and the OPA1622 converts those signals to single-ended outputs and drives the headphone jack.

## Board notes

- Firmware can shut down DAC conversion by switching off the 3.3 V AVCC rail, the 1.3 V DVDD rail, and the 80 MHz oscillator. VCCA and DVCC remain on the board's 3.3 V rail. The 80 MHz master clock requires the external 1.3 V DVDD rail at every sample rate.
- The ±8 V rails use RC filters for the I/V stage and ferrite-bead filters for the headphone amplifier to reduce supply noise.
- R42 and R43 are the DAC's I²C pull-ups. They were placed at the DAC because space around the MCU was limited.
- Q3 inverts the MCU data signal. R28 pulls the LED data line up to 5 V. The LED chain follows physical row order even though its reference numbers are out of sequence.
- To prevent audible pops, U14 holds the OPA1622 off until the USB supply is above its threshold and the MCU asserts `HP_AMP_REQ`.
- The OPA1612 schematic symbol omits exposed pad 9. On U10 and U11, the PCB copper intentionally connects that pad to `IV_VN` (V−), as specified by TI. KiCad reports the connection as a short to an unassigned pad.

## JLCPCB files

The Gerber archive, bill of materials (BOM), and component placement list (CPL) are in `jlcpcb/production_files/`.

The PJ-393-8A footprint (U13) defines two unnumbered 1.3 mm holes as plated through-holes with zero annular ring, likely due to footprint conversion. Call out these two holes as copper-free in the fabrication notes.
