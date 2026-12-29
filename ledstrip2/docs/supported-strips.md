# Supported strips

[← LED strip version 2](../README.md)

Designed from published measurements of bought strings, not from a strip on the bench (sources and numbers: `../requirements.md`, *Strip envelope*).

| Works | Does not work |
| --- | --- |
| Two-wire strings from a 2×AA, 3×AA or coin-cell box and USB strings: all LEDs in parallel, about 2.7–3.3 V at the wire, 40–250 mA (battery), more for long USB strings | Sets with a 24 V or 31 V plug-in transformer (LEDs in series groups; the label on the adapter says so, and they stay dark at 5 V) |
| Two-wire strings with two colour groups or "8 modes" (anti-parallel): detected, both halves driven, mix by mode button or colour temperature | Strings with three or more contacts at the controller, and "smart"/pixel strings with per-LED colours (also the two-wire ones with a remote) |
| Either way round at the connector | More than 1 A (`LK_STRIP_LIMIT_MA`), or more than 5.0 V − 0.48 V/A × current (4.5 V at 1 A, of which the bridge chip takes 0.3 V): a long USB string that keeps its own series resistor can be dimmer than on its plug |

Connect the bare string: cut off or bypass the battery box, the USB plug's controller and their series resistor. The driver limits the current itself; a resistor left in only costs voltage.
