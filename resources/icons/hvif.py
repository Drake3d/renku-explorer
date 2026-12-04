# SPDX-License-Identifier: MIT
#
# A small writer for HVIF, the vector icon format of RenkuOS (and Haiku), so
# icons can be drawn in code. It follows src/libs/icon/flat_icon in the
# RenkuOS tree: styles (solid colors and gradients), paths (with cubic
# curves) and shapes (a style, paths, and optional stroke or level of
# detail). Coordinates are on the 64 x 64 icon canvas.

import math
import struct

KAPPA = 0.5523


def _coord(value):
	if value < -128.0:
		value = -128.0
	if value > 192.0:
		value = 192.0
	rounded = round(value)
	if abs(value - rounded) < 0.001 and -32 <= rounded <= 95:
		return bytes([int(rounded) + 32])
	packed = int((value + 128.0) * 102.0) & 0x7fff
	return bytes([0x80 | (packed >> 8), packed & 0xff])


def _float24(value):
	if abs(value) < 1e-6:
		return b"\0\0\0"
	bits = struct.unpack(">I", struct.pack(">f", value))[0]
	sign = bits >> 31
	exponent = ((bits >> 23) & 0xff) - 127
	mantissa = bits & 0x7fffff
	if exponent < -32 or exponent > 31:
		raise ValueError("value out of range for a 24 bit float: %r" % value)
	packed = (sign << 23) | ((exponent + 32) << 17) | (mantissa >> 6)
	return bytes([packed >> 16, (packed >> 8) & 0xff, packed & 0xff])


def rgb(hex_color, alpha=255):
	hex_color = hex_color.lstrip("#")
	return (int(hex_color[0:2], 16), int(hex_color[2:4], 16),
		int(hex_color[4:6], 16), alpha)


class Solid:
	def __init__(self, color):
		self.color = color

	def encode(self):
		r, g, b, a = self.color
		if a == 255:
			return bytes([3, r, g, b])
		return bytes([1, r, g, b, a])


class Gradient:
	LINEAR = 0
	CIRCULAR = 1

	def __init__(self, kind, matrix, stops):
		self.kind = kind
		self.matrix = matrix
		self.stops = stops
			# (offset 0..1, color)

	@staticmethod
	def linear(start, end, stops):
		# gradient space runs from -64 to 64 along x
		dx, dy = end[0] - start[0], end[1] - start[1]
		scale = math.hypot(dx, dy) / 128.0
		angle = math.atan2(dy, dx)
		c, s = math.cos(angle) * scale, math.sin(angle) * scale
		center = ((start[0] + end[0]) / 2, (start[1] + end[1]) / 2)
		return Gradient(Gradient.LINEAR, (c, s, -s, c, center[0], center[1]),
			stops)

	@staticmethod
	def radial(center, radius, stops, squash=1.0):
		# gradient space runs from 0 to 64 out from the center
		scale = radius / 64.0
		return Gradient(Gradient.CIRCULAR,
			(scale, 0, 0, scale * squash, center[0], center[1]), stops)

	def encode(self):
		opaque = all(color[3] == 255 for _, color in self.stops)
		flags = 0x02 | (0x04 if opaque else 0)
		data = bytes([2, self.kind, flags, len(self.stops)])
		for value in self.matrix:
			data += _float24(value)
		for offset, color in self.stops:
			data += bytes([int(round(offset * 255))])
			data += bytes(color[:3] if opaque else color)
		return data


class Path:
	"""Points with in and out control points; straight segments have
	controls on their points."""

	def __init__(self, closed=True):
		self.points = []
		self.closed = closed

	def add(self, point, control_in=None, control_out=None):
		self.points.append((point, control_in or point, control_out or point))
		return self

	def encode(self):
		curves = any(p != i or p != o for p, i, o in self.points)
		flags = (0x02 if self.closed else 0) | (0 if curves else 0x08)
		data = bytes([flags, len(self.points)])
		for point, control_in, control_out in self.points:
			data += _coord(point[0]) + _coord(point[1])
			if curves:
				data += _coord(control_in[0]) + _coord(control_in[1])
				data += _coord(control_out[0]) + _coord(control_out[1])
		return data


def polygon(*points):
	path = Path()
	for point in points:
		path.add(point)
	return path


def ellipse(center, rx, ry=None):
	ry = rx if ry is None else ry
	x, y = center
	kx, ky = rx * KAPPA, ry * KAPPA
	path = Path()
	path.add((x, y - ry), (x - kx, y - ry), (x + kx, y - ry))
	path.add((x + rx, y), (x + rx, y - ky), (x + rx, y + ky))
	path.add((x, y + ry), (x + kx, y + ry), (x - kx, y + ry))
	path.add((x - rx, y), (x - rx, y + ky), (x - rx, y - ky))
	return path


def rounded_rect(left, top, right, bottom, radius):
	k = radius * KAPPA
	path = Path()
	path.add((left + radius, top), (left + radius - k, top), (left + radius, top))
	path.add((right - radius, top), (right - radius, top),
		(right - radius + k, top))
	path.add((right, top + radius), (right, top + radius - k),
		(right, top + radius))
	path.add((right, bottom - radius), (right, bottom - radius),
		(right, bottom - radius + k))
	path.add((right - radius, bottom), (right - radius + k, bottom),
		(right - radius, bottom))
	path.add((left + radius, bottom), (left + radius, bottom),
		(left + radius - k, bottom))
	path.add((left, bottom - radius), (left, bottom - radius + k),
		(left, bottom - radius))
	path.add((left, top + radius), (left, top + radius),
		(left, top + radius - k))
	return path


class Icon:
	def __init__(self):
		self.styles = []
		self.paths = []
		self.shapes = []

	def _index(self, items, item):
		for i, existing in enumerate(items):
			if existing is item:
				return i
		items.append(item)
		return len(items) - 1

	def fill(self, style, *paths, min_scale=None, max_scale=None):
		self.shapes.append((style, paths, None, min_scale, max_scale))

	def stroke(self, style, width, *paths, round_joins=True, min_scale=None,
			max_scale=None):
		self.shapes.append((style, paths, width if round_joins else -width,
			min_scale, max_scale))

	def encode(self):
		shapes = []
		for style, paths, stroke, min_scale, max_scale in self.shapes:
			shapes.append((self._index(self.styles, style),
				[self._index(self.paths, path) for path in paths], stroke,
				min_scale, max_scale))
		if max(len(self.styles), len(self.paths), len(self.shapes)) > 255:
			raise ValueError("too many styles, paths or shapes")

		data = b"ncif"
		data += bytes([len(self.styles)])
		for style in self.styles:
			data += style.encode()
		data += bytes([len(self.paths)])
		for path in self.paths:
			data += path.encode()
		data += bytes([len(shapes)])
		for style, paths, stroke, min_scale, max_scale in shapes:
			flags = 0
			if stroke is not None:
				flags |= 0x10
			if min_scale is not None or max_scale is not None:
				flags |= 0x08
			data += bytes([10, style, len(paths)]) + bytes(paths)
			data += bytes([flags])
			if flags & 0x08:
				data += bytes([int(round((min_scale or 0) * 63.75)),
					int(round(min(max_scale or 4, 4) * 63.75))])
			if stroke is not None:
				join = 2 if stroke > 0 else 0
					# agg round_join, miter_join; round caps
				data += bytes([1, 23, int(round(abs(stroke))) + 128,
					join | (2 << 4), 4])
		return data


def rdef_hex(data):
	text = ""
	hexed = data.hex().upper()
	for i in range(0, len(hexed), 64):
		text += '\t$"%s"\n' % hexed[i:i + 64]
	return text
