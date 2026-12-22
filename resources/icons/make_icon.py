#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
#
# Draws the RenkuOS Tansu icon in the RenkuOS style: a tansu, the Japanese
# chest of drawers the app is named after, in navy lacquer with metal pulls
# and the logo's orange dot as the lock of its middle drawer, seen a little
# from above like the other RenkuOS icons. Writes RenkuOSTansu.hvif next to
# this script and the icon resource in ../RenkuOSTansu.rdef.
#
#   make_icon.py
#
# hvif.py comes from Dock (github.com/Drake3d/renku-dock), which has the
# same authors and license.

import os

from hvif import Gradient, Icon, Path, Solid, ellipse, polygon, rdef_hex, \
	rgb

HERE = os.path.dirname(os.path.abspath(__file__))

NAVY = "#1D2A3A"
ORANGE = "#FC5B01"
OUTLINE = rgb("#0E151F")
SMALL = 0.6


def outline(icon, path):
	icon.stroke(Solid(OUTLINE), 1, path, min_scale=SMALL)
	icon.stroke(Solid(OUTLINE), 2, path, max_scale=SMALL)


def drawer(icon, left, top, right, bottom):
	face = polygon((left, top), (right, top), (right, bottom), (left, bottom))
	icon.fill(Gradient.linear((0, top), (0, bottom), [(0, rgb("#6A88B5")),
			(1, rgb("#2A3D59"))]), face)
	icon.stroke(Solid(OUTLINE), 1, face, min_scale=SMALL)
	icon.stroke(Solid(rgb("#FFFFFF", 120)), 1,
		polygon((left + 1, top + 1), (right - 1, top + 1)),
		round_joins=False, min_scale=SMALL)


def pull(icon, x, y, half):
	# a metal bar handle on two posts
	bar = Path(closed=False).add((x - half, y)).add((x + half, y))
	icon.stroke(Solid(OUTLINE), 3, bar, min_scale=SMALL)
	icon.stroke(Solid(rgb("#E3E8EF")), 1.5, bar, min_scale=SMALL)
	icon.stroke(Solid(rgb("#E3E8EF")), 2, bar, max_scale=SMALL)


def tansu():
	icon = Icon()

	# shadow on the ground
	icon.fill(Gradient.radial((33, 58), 29, [(0, rgb("#000000", 110)),
			(1, rgb("#000000", 0))], squash=0.2),
		ellipse((33, 58), 29, 5.5), min_scale=SMALL)

	# the chest: top, right side and front, seen a little from above
	top = polygon((5, 19), (14, 12), (58, 12), (49, 19))
	icon.fill(Gradient.linear((14, 12), (49, 19), [(0, rgb("#6683AE")),
			(1, rgb("#34496A"))]), top)
	side = polygon((49, 19), (58, 12), (58, 50), (49, 57))
	icon.fill(Gradient.linear((49, 0), (58, 0), [(0, rgb("#172436")),
			(1, rgb("#0B121B"))]), side)
	front = polygon((5, 19), (49, 19), (49, 57), (5, 57))
	icon.fill(Gradient.linear((0, 19), (0, 57), [(0, rgb("#2E4363")),
			(1, rgb(NAVY))]), front)
	body = polygon((5, 19), (14, 12), (58, 12), (58, 50), (49, 57), (5, 57))
	outline(icon, body)
	icon.stroke(Solid(OUTLINE), 1, Path(closed=False).add((5, 19))
		.add((49, 19)).add((58, 12)), round_joins=False, min_scale=SMALL)
	icon.stroke(Solid(OUTLINE), 1, Path(closed=False).add((49, 19))
		.add((49, 57)), min_scale=SMALL)

	# metal fittings on the corners, as on a real tansu
	for x, y, dx, dy in ((5, 19, 1, 1), (49, 19, -1, 1), (5, 57, 1, -1),
			(49, 57, -1, -1)):
		corner = polygon((x, y), (x + 6 * dx, y), (x + 6 * dx, y + 2 * dy),
			(x + 2 * dx, y + 2 * dy), (x + 2 * dx, y + 6 * dy), (x, y + 6 * dy))
		icon.fill(Gradient.linear((x, y), (x + 6 * dx, y + 6 * dy),
				[(0, rgb("#F2F5F9")), (1, rgb("#9AA6B6"))]), corner,
			min_scale=SMALL)
		icon.stroke(Solid(OUTLINE), 1, corner, min_scale=SMALL)

	# two small drawers over two wide ones
	drawer(icon, 8, 22, 26, 31)
	drawer(icon, 28, 22, 46, 31)
	drawer(icon, 8, 33, 46, 43)
	drawer(icon, 8, 45, 46, 54)
	pull(icon, 17, 26.5, 3.5)
	pull(icon, 37, 26.5, 3.5)
	pull(icon, 18, 49.5, 4)
	pull(icon, 36, 49.5, 4)

	# the logo's orange dot as the lock of the middle drawer
	icon.fill(Gradient.radial((25.8, 36.8), 6, [(0, rgb("#FFC59E")),
			(0.5, rgb(ORANGE)), (1, rgb("#9E3300"))]),
		ellipse((27, 38), 4.5))
	outline(icon, ellipse((27, 38), 4.5))
	return icon


BEGIN = "// BEGIN ICON: drawn by icons/make_icon.py, don't edit by hand\n"
END = "// END ICON\n"


def main():
	data = tansu().encode()
	with open(os.path.join(HERE, "RenkuOSTansu.hvif"), "wb") as f:
		f.write(data)
	print("RenkuOS Tansu: %d bytes" % len(data))

	path = os.path.join(HERE, "..", "RenkuOSTansu.rdef")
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
