#!/usr/bin/env python3
# SPDX-License-Identifier: CC0-1.0
# SPDX-FileCopyrightText: 2026 SEN Labs e.U.
"""Makes a PDF from a text fixture (refs-*.txt): one page of the PDF for each page of the text (form feed), Helvetica 10 pt, one line of the text for each line of the page.
Characters that the standard encoding (Windows-1252) has not are written as they are in ASCII (Ł as L). No libraries needed.
Usage: make-pdf.py refs-apa.txt refs-apa.pdf"""
import sys
import unicodedata

EXTRA = {'\u0141': 'L', '\u0142': 'l', '\u00d8': 'O', '\u00f8': 'o', '\u0110': 'D', '\u0111': 'd'}

def ascii_fold(ch):
    if ch in EXTRA:
        return EXTRA[ch]
    try:
        ch.encode('cp1252')
        return ch
    except UnicodeEncodeError:
        d = unicodedata.normalize('NFKD', ch)
        d = ''.join(c for c in d if not unicodedata.combining(c))
        return d if d and all(ord(c) < 128 for c in d) else '?'

def escape(line):
    line = ''.join(ascii_fold(c) for c in line)
    data = line.encode('cp1252')
    return data.replace(b'\\', b'\\\\').replace(b'(', b'\\(').replace(b')', b'\\)')

def main(src, dst):
    text = open(src, encoding='utf-8').read()
    pages = []
    for page in text.split('\f'):
        lines = page.split('\n')
        # (a page of the PDF holds 62 lines; a longer one goes over to the next)
        for i in range(0, max(len(lines), 1), 62):
            pages.append(lines[i:i + 62])
    objects = []
    def add(data):
        objects.append(data)
        return len(objects)
    catalog = add(b'')           # 1
    pages_obj = add(b'')         # 2
    font = add(b'<< /Type /Font /Subtype /Type1 /BaseFont /Helvetica /Encoding /WinAnsiEncoding >>')   # 3
    kids = []
    for lines in pages:
        content = b'BT /F1 10 Tf 12 TL 50 780 Td\n'
        for line in lines:
            content += b'(' + escape(line) + b') Tj T*\n'
        content += b'ET'
        stream = add(b'<< /Length %d >>\nstream\n' % len(content) + content + b'\nendstream')
        page = add(b'<< /Type /Page /Parent 2 0 R /MediaBox [0 0 595 842] /Resources << /Font << /F1 3 0 R >> >> /Contents %d 0 R >>' % stream)
        kids.append(page)
    objects[catalog - 1] = b'<< /Type /Catalog /Pages 2 0 R >>'
    objects[pages_obj - 1] = b'<< /Type /Pages /Kids [' + b' '.join(b'%d 0 R' % k for k in kids) + b'] /Count %d >>' % len(kids)
    out = b'%PDF-1.4\n'
    offsets = []
    for number, data in enumerate(objects, 1):
        offsets.append(len(out))
        out += b'%d 0 obj\n' % number + data + b'\nendobj\n'
    xref = len(out)
    out += b'xref\n0 %d\n0000000000 65535 f \n' % (len(objects) + 1)
    for offset in offsets:
        out += b'%010d 00000 n \n' % offset
    out += b'trailer\n<< /Size %d /Root 1 0 R >>\nstartxref\n%d\n%%%%EOF\n' % (len(objects) + 1, xref)
    open(dst, 'wb').write(out)

if __name__ == '__main__':
    main(sys.argv[1], sys.argv[2])
