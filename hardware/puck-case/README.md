# Controller puck case

A round, two-part snap-fit case (62 mm across, 13 mm tall) for a
Seeed Studio XIAO ESP32-S3 and its stick-on 2.4 GHz antenna, with BOOT/SYNC and
RESET buttons printed into the lid. The left button is labelled SYNC.

![Case preview](preview.png)

**The fit has been test printed. The new lid top has not.**

## Files

| File | What it is |
| --- | --- |
| `print/puck-case.3mf` | Both parts laid out with their print settings |
| `print/base.stl`, `print/lid.stl` | The parts on their own |
| `puck-case.step` | The assembly, for other CAD tools |
| `source/` | The editable design (Partdown, the 3D Builds format) |

The STL, 3MF, STEP and preview files are exports of `source/`, so re-export them after a design change.

## You need

- XIAO ESP32-S3 without header pins, with its antenna
- PETG filament (the base is slate blue, the lid bone white so the LEDs show through)
- A USB-C data cable whose plug body is at most about 13 x 7 mm
- A craft knife and tweezers

## Print

PETG, 0.2 mm layers.

| Part | Walls | Infill |
| --- | --- | --- |
| Base | 4 | 20% |
| Lid | 2 | 100% |

For the lid, turn on "Only one wall on first layer" (Bambu Studio or OrcaSlicer).
It prints top side down, so the labels are the first layers on the plate.

## Assemble

1. Free the two button pads in the lid and the four curved springs in the base. Trim any bridged slits.
2. Before powering the board, clip the antenna lead onto its socket.
3. Drop the board into the base, chips up, USB in the front notch. Lead the antenna wire out through the gap behind it.
4. Stick the antenna on the raised deck and loop the spare wire clear of the springs.
5. Match the USB notches and press the lid until all four springs click.

To open it, twist a coin in the slot at the back and lift. Do not twist the lid off.

## Fit

A simulation estimates about 4.6 kg of force to open the lid. Depending on how
far the printer's surfaces run over or under the drawing, the estimate ranges
from about 1 kg to 12 kg, so check the snap on your first print.
