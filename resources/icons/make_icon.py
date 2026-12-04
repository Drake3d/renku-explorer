#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
#
# Draws the Renku Explorer icon in the RenkuOS style: an open navy folder with a
# sheet of paper in it and the logo's orange dot on its front, seen at
# a slight angle like the other RenkuOS icons. Writes RenkuExplorer.hvif next to
# this script and the icon resource in ../RenkuExplorer.rdef.
#
#   make_icon.py
#
# hvif.py comes from Dock (github.com/Drake3d/renku-dock), which has the
# same authors and license.

import os

from hvif import Gradient, Icon, Solid, ellipse, polygon, rdef_hex, rgb, \
	rounded_rect

HERE = os.path.dirname(os.path.abspath(__file__))

NAVY = "#1D2A3A"
ORANGE = "#FC5B01"
PAPER = "#EFE9DD"
OUTLINE = rgb("#0E151F")
SMALL = 0.6


def outline(icon, path):
	icon.stroke(Solid(OUTLINE), 1, path, min_scale=SMALL)
	icon.stroke(Solid(OUTLINE), 2, path, max_scale=SMALL)


def folder():
	icon = Icon()

	# shadow on the ground
	icon.fill(Gradient.radial((34, 58), 28, [(0, rgb("#000000", 110)),
			(1, rgb("#000000", 0))], squash=0.2),
		ellipse((34, 58), 28, 5.5), min_scale=SMALL)

	# the back of the folder with its tab
	back = polygon((5, 13), (22, 13), (26, 17), (55, 17), (55, 52), (5, 52))
	icon.fill(Gradient.linear((5, 13), (55, 52), [(0, rgb("#3D587C")),
			(1, rgb("#0B121B"))]), back)
	outline(icon, back)

	# a sheet of paper standing in it
	sheet = polygon((13, 21), (49, 21), (49, 46), (13, 46))
	icon.fill(Gradient.linear((13, 21), (49, 46), [(0, rgb("#FFFFFF")),
			(1, rgb(PAPER))]), sheet)
	outline(icon, sheet)
	for y in (27, 32, 37):
		icon.stroke(Solid(rgb("#BAC2CE")), 1.5, polygon((18, y), (44, y)),
			round_joins=False, min_scale=SMALL)

	# the front, leaning forward
	front = polygon((2, 29), (58, 29), (54, 56), (6, 56))
	icon.fill(Gradient.linear((0, 29), (0, 56), [(0, rgb("#55709A")),
			(0.45, rgb(NAVY)), (1, rgb("#101A26"))]), front)
	outline(icon, front)
	icon.stroke(Solid(rgb("#FFFFFF", 150)), 1, polygon((4, 30.5), (56, 30.5)),
		round_joins=False, min_scale=SMALL)

	# the logo's orange dot
	icon.fill(Gradient.radial((28.5, 40.5), 7, [(0, rgb("#FFC59E")),
			(0.5, rgb(ORANGE)), (1, rgb("#9E3300"))]),
		ellipse((30, 42), 5.5))
	outline(icon, ellipse((30, 42), 5.5))
	return icon


BEGIN = "// BEGIN ICON: drawn by icons/make_icon.py, don't edit by hand\n"
END = "// END ICON\n"


def main():
	data = folder().encode()
	with open(os.path.join(HERE, "RenkuExplorer.hvif"), "wb") as f:
		f.write(data)
	print("Renku Explorer: %d bytes" % len(data))

	path = os.path.join(HERE, "..", "RenkuExplorer.rdef")
	text = open(path).read()
	block = BEGIN + "\nresource vector_icon {\n%s};\n" % rdef_hex(data) + END
	if BEGIN in text:
		start = text.index(BEGIN)
		end = text.index(END) + len(END)
		text = text[:start] + block + text[end:]
	else:
		text = text.rstrip("\n") + "\n\n" + block
	open(path, "w").write(text)


if __name__ == "__main__":
	main()
