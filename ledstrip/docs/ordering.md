# Ordering and assembly

[← LED strip version 1](../README.md)

What to order for the board in [`../kicad/`](../kicad/), what it costs and what to check first. File names are relative to `kicad/`.

## Before ordering
1. Schematic: ERC is clean (0 violations, KiCad 10.0.8). The net `FET_D` intentionally has only Q1 (common drain).
2. Board: routed (Freerouting), GND zones filled, DRC without errors. No via holes in SMD pads (vias are tented; only the 6 thermal vias in the exposed pad of U2 are intended), so paste cannot wick away during hot-air soldering. Net class "Power" (0.6 mm) for VBAT/BAT_P/VBUS/VLED/GND/BAT_N/SW_NODE/LED_N/+3V3. After changes, refill zones (key B) and run DRC.
   - Keep the loop TPS61023 (SW → VOUT) – C5/C12 – GND short. SW_NODE only on F.Cu and as small as possible. No tracks on B.Cu under the boost cell.
   - The antenna part of the module overhangs the top edge by 5.2 mm: no board and no battery under the antenna.
   - The board is 23 × 97.5 mm; the 18650 holder BT1 sits on the bottom side (pins soldered on top), the cell ends about 11 mm before the antenna end. On the bottom edge, USB-C sits in the middle, the charge LEDs to its left, SW1 to its right (BOOT/on-off, pressed sideways from below, Panasonic EVQ-P7C); the chain connector J3 on the right edge. Height with holder about 25 mm.
3. Insert the cell with its "+" at the "+" of the holder (bottom silkscreen). Q3 protects against reversal. Use protected cells only (the holder is made for their length).
4. Check all footprints against the datasheets of the purchased parts, especially USB-C (GCT USB4105-GF-A), DFN-10 (MCP73833), SOT-563 (TPS61023, pads per TI land pattern 0.67 × 0.3 mm), JST S2B-PH-SM4-TB and the MPD BH-18650-PC holder.
5. Upload `ledstrip.kicad_pcb` (or `fab/ledstrip-gerber.zip`) to AISLER: 2 layers, 1.6 mm, ENIG, 6 boards, plus an SMD stencil (top only; BT1 on the bottom is through-hole). The module antenna overhangs the top edge by 5.2 mm; that is part of the component, not of the board outline.

## Cost for 6 boards, self-assembled
As of 2026-11-30, estimate incl. 19 % VAT.

| Item | Cost |
|---|---|
| AISLER boards, 2 layers, ENIG, 23 × 97.5 mm, 2 sets of 3 | approx. €34 |
| AISLER SMD stencil | approx. €8 |
| Parts from DigiKey (quantities in `order_list.csv`, incl. spares, rounded up to price breaks; incl. 7 pre-crimped JST PH cables for the fairy light; cart 2026-12-03: €148.41 net, free shipping) | approx. €177 |
| Lead-free solder paste (Chip Quik SMD291SNL10T4), stencil squeegee, tack flux, Kapton tape from DigiKey (in `order_list.csv`) | approx. €65 |
| **Total without batteries** | **approx. €284 (about €47 per board)** |
| Protected 18650 cells × 7 incl. 1 spare (Keeppower P1835J, akkuteile.de item 12049, €9.60 incl. VAT from 4 pcs, free shipping in Germany from €60) | approx. €67 |

- Assembly with a hot-air station (available): print the paste with the stencil and squeegee (board taped flat between two spare boards), place the parts, reflow with hot air; BT1 on the bottom with the iron. DFN-10, SOT-563, USB-C and the module (pads underneath) need paste; the rest could also be soldered with the iron and flux. Isopropyl alcohol from a local shop.
- For comparison (5 / 10 boards): JLCPCB Economic PCBA approx. €205–230 / €280–300 (LCSC lacks ESP32-H2-MINI-1-H4S, TL3342, USB4105-GF-A, S-8261, DMN2024UTS), AISLER Amazing Assembly approx. €430 / €520.
- Lead times: ESP32-H2-MINI-1-H4S at DigiKey only about 200 pcs. (then 17 weeks), S-8261 manufacturer lead time 16 weeks.
- Prices researched from price lists/shops, not a real quote; check in the AISLER configurator and the DigiKey cart before ordering.
