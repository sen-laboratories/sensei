#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# SPDX-FileCopyrightText: 2026 SEN Labs e.U.
"""
The application icon of Paperboy: a simplified drawing of its logo, an open book (text on the left page, a graph on the right one) with a brain behind it.
Filled paths only (no strokes, no gradients), a darker shape under each one gives the outline, so that sento/tools/svg2hvif.py can make the vector icon.

    paperboy-icon.py > paperboy-icon.svg
    ../../../../sento/tools/svg2hvif.py paperboy-icon.svg --no-fit --rdef      the resource vector_icon for Resources.rdef
"""
import math

INK = '#1d4457'


def circle(cx, cy, r):
    k = 0.5523 * r
    return (f'M{cx - r:.2f} {cy:.2f} C{cx - r:.2f} {cy - k:.2f} {cx - k:.2f} {cy - r:.2f} {cx:.2f} {cy - r:.2f} '
            f'C{cx + k:.2f} {cy - r:.2f} {cx + r:.2f} {cy - k:.2f} {cx + r:.2f} {cy:.2f} '
            f'C{cx + r:.2f} {cy + k:.2f} {cx + k:.2f} {cy + r:.2f} {cx:.2f} {cy + r:.2f} '
            f'C{cx - k:.2f} {cy + r:.2f} {cx - r:.2f} {cy + k:.2f} {cx - r:.2f} {cy:.2f} Z')


def poly(*points):
    return 'M' + ' L'.join(f'{x:.2f} {y:.2f}' for x, y in points) + ' Z'


def edge(a, b, width):
    (x1, y1), (x2, y2) = a, b
    dx, dy = y2 - y1, x1 - x2
    n = math.hypot(dx, dy) / (width / 2)
    dx, dy = dx / n, dy / n
    return poly((x1 + dx, y1 + dy), (x2 + dx, y2 + dy), (x2 - dx, y2 - dy), (x1 - dx, y1 - dy))


def shape(d, fill, opacity=None):
    extra = f' fill-opacity="{opacity}"' if opacity is not None else ''
    return f'  <path d="{d}" fill="{fill}"{extra}/>'


def make():
    o = []
    # the brain behind the book: lobes with an outline, a darker line between the halves
    lobes = [(21, 19, 8.5), (32, 14.5, 9.5), (43, 19, 8.5), (26, 25, 8), (38, 25, 8)]
    for cx, cy, r in lobes:
        o.append(shape(circle(cx, cy, r + 1.5), '#a04a6c'))
    for cx, cy, r in lobes:
        o.append(shape(circle(cx, cy, r), '#f4a0bc'))
    o.append(shape(edge((32, 6.5), (32, 29), 1.2), '#c8708f'))
    for cx, cy in ((24, 16), (40, 16), (28, 23), (36, 23)):
        o.append(shape(circle(cx, cy, 1.5), '#d9799b'))

    # the book: cover, the pages (left: text, right: dark with the graph) and the edge of the leaves
    o.append(shape(poly((2, 27), (31.5, 30.5), (32.5, 30.5), (62, 27), (62, 57.5), (32.5, 60.5), (31.5, 60.5), (2, 57.5)), INK))
    o.append(shape(poly((5, 56.2), (31, 59.2), (31, 57.6), (5, 54.6)), '#b8c4cf'))
    o.append(shape(poly((33, 59.2), (59, 56.2), (59, 54.6), (33, 57.6)), '#b8c4cf'))
    o.append(shape(poly((5, 29.6), (31, 32.8), (31, 55.8), (5, 52.6)), '#f6f8fa'))
    o.append(shape(poly((33, 32.8), (59, 29.6), (59, 52.6), (33, 55.8)), '#245a73'))
    slope = (32.8 - 29.6) / 26.0
    for offset in (5, 8.5, 12, 15.5, 19, 22):
        x1, x2 = 8.5, 28.0
        y1 = 29.6 + (x1 - 5) * slope + offset
        y2 = 29.6 + (x2 - 5) * slope + offset
        o.append(shape(edge((x1, y1), (x2, y2), 1.3), '#98a2ae'))

    # the graph on the right page
    nodes = [(40, 39, '#2eaa3c'), (49, 36, '#f08a24'), (54, 43, '#2f6fe0'), (44.5, 46, '#16b8b8'), (51.5, 49.5, '#f08a24'), (38, 49, '#8fc43c')]
    links = [(0, 1), (1, 2), (1, 3), (0, 3), (3, 4), (2, 4), (3, 5)]
    for a, b in links:
        o.append(shape(edge(nodes[a][:2], nodes[b][:2], 1.5), '#7fd0d8'))
    for x, y, color in nodes:
        o.append(shape(circle(x, y, 3.0), '#0f2f3d'))
        o.append(shape(circle(x, y, 2.1), color))
    return '\n'.join(o)


print('<?xml version="1.0" encoding="UTF-8"?>')
print('<!-- Paperboy application icon (64x64): made by paperboy-icon.py, filled paths for svg2hvif.py -->')
print('<svg xmlns="http://www.w3.org/2000/svg" width="64" height="64" viewBox="0 0 64 64">')
print(make())
print('</svg>')
