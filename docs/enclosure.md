# A box for the display

![The box](images/enclosure.png)

A 3D printable box in two parts, in [enclosure/](https://github.com/grodansparadis/vscp-demo-esp32-t-hmi-energy/tree/main/enclosure):

| File | |
| --- | --- |
| `t_hmi_back.stl` | The back shell. The board is screwed to four standoffs in it |
| `t_hmi_bezel.stl` | The front, with a window for the display. Already turned face down for printing |
| `t_hmi_box.step` | Both parts and a simple model of the board, for a CAD program |
| `t_hmi_box.py` | The FreeCAD script that makes the files above. All sizes are at the top of it |

The box is 85 x 56 x 17 mm. The board outline, the mounting holes and the positions of the connectors and buttons are from LilyGO's drawing of the board (`T-HMI.dxf` in the [T-HMI repository](https://github.com/Xinyuan-LilyGO/T-HMI)).

!> The heights of the parts (how far the display stands above the board, and the connectors below it) are not in LilyGO's drawing; they are estimates. **Measure your board** and change the values under `HEIGHTS` in `t_hmi_box.py` before printing, or print the back shell first and check the fit.

## Openings

Seen from the front, with the USB-C connector on the left:

| Side | |
| --- | --- |
| Left | USB-C, and openings for the cables of the 5 V and battery connectors |
| Top | SD card (with a recess for a finger nail), the ON/OFF switch, a pin hole for reset, and a tongue in the wall that presses BOOT |
| Bottom | The three Grove connectors, and a small round mark where a magnet works the reed switch (IO21) |
| Back | Ventilation slots, and two keyholes for hanging the box on a wall (screws 39.5 mm apart) |

The openings for the Grove and power cables and the keyholes can be turned off at the top of the script (`GROVE_OPENINGS`, `PH_OPENINGS`, `KEYHOLES`).

## Printing

- PLA or PETG, 0.2 mm layers, 3 walls. No supports are needed: print the back shell standing on its back and the bezel face down
- The BOOT tongue must be able to bend. If it is too stiff, make the wall thinner there (in the script, the tongue is 1 mm thinner than the wall)

## Assembly

1. Put the SD card in the board first if you want it, then lay the board in the back shell with the display up, connectors to the left
2. Screw the board to the standoffs with four M2 x 6 mm self-tapping screws (or M2 screws, the holes are 1.7 mm for tapping)
3. Put the bezel on and screw it to the corners with four M2 x 8 mm countersunk screws

?> Do not tighten the bezel hard. The bezel must not press on the touch panel: a resistive touch screen that is pressed at its edge sees touches that are not there. There is a 0.4 mm gap (`BEZEL_GAP`); make it larger if the display reacts by itself.

## Making the files

The script needs [FreeCAD](https://www.freecad.org) 1.0 or later:

```bash
cd enclosure
freecadcmd -c "exec(open('t_hmi_box.py').read())"
```

It prints the size of the box, checks that the board model does not collide with the box, and writes the STL and STEP files. Open `t_hmi_box.step` in FreeCAD to see the board in the box.
