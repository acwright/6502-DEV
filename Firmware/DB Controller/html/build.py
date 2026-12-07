#!/usr/bin/env python3
"""Builds the page into the firmware: html/page.html, with the font put in and
the whole gzipped, becomes lib/net/page.c, an array kept in the Teensy's flash.
Its ETag is the firmware's version and the page's CRC-32, so a browser keeps its
copy until either changes.

  html/build.py           write lib/net/page.c
  html/build.py --check   exit 1 if lib/net/page.c isn't what page.html makes

Needs nothing but python3. The same page always makes the same bytes.
"""
import base64, gzip, os, re, sys, zlib

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
OUT = os.path.join(ROOT, 'lib', 'net', 'page.c')


def build():
    page = open(os.path.join(HERE, 'page.html'), encoding='utf-8').read()
    font = base64.b64encode(open(os.path.join(HERE, 'BebasNeue-Regular.woff2'), 'rb').read()).decode()
    if page.count('@@FONT@@') != 1:
        sys.exit('build.py: page.html must hold @@FONT@@ once')
    page = page.replace('@@FONT@@', font).encode('utf-8')
    data = gzip.compress(page, compresslevel=9, mtime=0)
    version = re.search(r'#define DBC_VERSION "([^"]+)"', open(os.path.join(ROOT, 'lib', 'control', 'Control.h')).read()).group(1)
    etag = f'"{version}-{zlib.crc32(page):08x}"'
    rows = [', '.join(f'0x{b:02x}' for b in data[i:i + 16]) for i in range(0, len(data), 16)]
    text = ('/* Made by html/build.py from html/page.html: change those, not this. */\n'
            '#include "page.h"\n\n'
            f'/* {len(page):,} bytes of HTML, {len(data):,} gzipped. */\n'
            f'const uint8_t DBC_PAGE[{len(data)}] DBC_PAGE_IN_FLASH = {{\n  ' + ',\n  '.join(rows) + '\n};\n'
            f'const uint32_t DBC_PAGE_LENGTH = {len(data)};\n'
            f'const char DBC_PAGE_ETAG[] = "{etag.replace(chr(34), chr(92) + chr(34))}";\n')
    return text, len(page), len(data)


def main():
    text, raw, packed = build()
    if '--check' in sys.argv:
        current = open(OUT).read() if os.path.exists(OUT) else ''
        if current != text:
            sys.exit('lib/net/page.c is not what html/page.html makes: run html/build.py')
        print(f'page: lib/net/page.c is current ({raw:,} bytes, {packed:,} gzipped)')
        return
    open(OUT, 'w').write(text)
    print(f'page: {raw:,} bytes of HTML, {packed:,} gzipped, in lib/net/page.c')


if __name__ == '__main__':
    main()
