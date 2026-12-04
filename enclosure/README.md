# Box for the LilyGO T-HMI

3D printable two-part box (back shell and front bezel) for the energy display. See [docs/enclosure.md](../docs/enclosure.md) for openings, printing and assembly.

Regenerate the STL and STEP files with FreeCAD 1.0 or later:

```bash
freecadcmd -c "exec(open('t_hmi_box.py').read())"
```

The heights in `t_hmi_box.py` (under `HEIGHTS`) are estimates: measure your board before printing.
