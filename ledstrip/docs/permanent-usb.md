# Permanent USB (charge hold, optional rework)

[← LED strip version 1](../README.md)

The MCP73833 always charges to 4.2 V and starts again at 4.05 V (96.5 %; the AMI version has no safety timer). That is safe, but a cell that stays plugged in for months sits at 85–100 % and ages faster. The firmware cannot change this on the unmodified board.

With one diode removed and one wire added, the firmware can pause the charger (since 0.3.0): THERM below 0.25 V suspends the charge (datasheet DS22005B, 5.1.4). For the first 24 h on USB (`LK_USB_HOLD_AFTER_H`) the cell is charged fully as before; after that it is kept at about 65–80 % (`LK_USB_HOLD_START_MV`, `LK_USB_HOLD_STOP_MV`) until the next unplug or restart. **Not tried on a board yet**; the switching logic was checked with a cell model.

Flash 0.3.0 or later **first**: older firmware switches a pull-up onto the pin, which shifts the charger's temperature window. Then, without USB and with the cell removed:

```
 board seen from the top, antenna up

   |                      |
   | TH1 [o]=[ ]          |   left edge, about 40 mm below the top edge
   |      |               |   left pad = THERM (the right one is GND)
   |      | thin insulated wire, about 45 mm
   |      |               |
   | D4  [ ]=[ ]          |   stays
   | D5  [ ] [o]          |   remove the diode, wire to its RIGHT pad (DONE_STAT)
   |      [USB-C]         |
```

Check before inserting the cell: TH1's left pad to GND still reads about 10 kΩ at room temperature, not 0 Ω. With USB the log then shows `Charge hold available (DONE_STAT wired to THERM)`; while charging is paused the status line says `(paused)` and both charge LEDs are off. The green LED still works, "full" is derived from the voltage. The firmware recognizes the wire by itself, so all boards run the same firmware.
