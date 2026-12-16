# Mizunagi Case Builder

Builds the Mizunagi USB DAC enclosure from CadQuery parameters, including the top and bottom shells, button caps, and light guide.

## Setup

- Install [uv](https://docs.astral.sh/uv/getting-started/installation/).
- Use Python 3.12 through 3.14. `uv run` installs the dependency versions specified in `pyproject.toml`.

## Run the builder

Run from `case/builder`.

```sh
uv run build_case.py             # Write files to ./out
uv run build_case.py output-dir  # Write files to a custom directory
```

The build takes about one to two minutes. It reports interference volumes between the printed parts and the PCB, USB connector, headphone jack, and buttons. These volumes should all be zero.

## Output

| File | Purpose | Material |
|---|---|---|
| Mizunagi_Case_Top.step | Top shell | 9000HE |
| Mizunagi_Case_Bottom.step | Bottom shell | 9000HE |
| Mizunagi_Light_Guide.step | Light guide | 8001 |
| Mizunagi_Button_Caps_Set.step | Button caps with V-notched runners | Grey Resin |
| Mizunagi_Case_Assembly.step | Assembly for fit checks | — |
| Mizunagi_PCB_Reference.step | PCB reference model | — |

## Coordinates

- X = x_KiCad − 202 and Y = 63.075 − y_KiCad.
- The PCB bottom is at Z = 0, the PCB top is at Z = 1.6, and the shells meet at Z = −0.6.

## Common parameters

- `WALL`, `GAP`, and `FLOOR_T` set the wall thickness, PCB clearance, and floor thickness.
- `SNAPS`, `HOOK_*`, and `ARM_*` control snap-fit positions and hook geometry.
- `CAP_*` and `BTN_*` control the button caps and openings.
- `PC_D` sets the diameter of the BOOT and RESET access holes.
- `OM_*` controls the USB-C opening.
- `LABEL_ITEMS` defines the text on the bottom shell.

## Bundled assets

- `fonts/LINESeedJP-800-subset.ttf` contains the LINE Seed JP ExtraBold glyphs used by the builder (SIL Open Font License).
- `models/AUDIO-TH_PJ-393-8A.step` is the headphone jack model used for interference checks.
