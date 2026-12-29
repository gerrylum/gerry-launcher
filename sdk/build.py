#!/usr/bin/env python3
"""Builds an app into the one file that goes into the "apps" folder of the memory card.

Usage: build.py <app folder> [output file]
The app folder has an app.json: {"id": "dice", "name": "Dice", "version": 1, "tint": [r, g, b, strength], "plain": true, "sources": ["dice.c"]}
and an icon.bin (or an icon.png, which needs Pillow). Needs xtensa-esp32s3-elf-gcc on the PATH and pyelftools; ESP-IDF's export script sets up both.
"""
import json, os, struct, subprocess, sys, tempfile, zlib
from elftools.elf.elffile import ELFFile

SDK = os.path.dirname(os.path.abspath(__file__))
GCC = os.environ.get('APP_CC', 'xtensa-esp32s3-elf-gcc')
API = 1
ICON = 216840
FAST_MOST, SLOW_MOST = 32 << 10, 3 << 20
BASES = {'CODE': 0x42000000, 'DATA': 0x3C000000, 'FAST': 0x3FC90000}
SHIFT = {'CODE': 0x00100000, 'DATA': 0x00200000, 'FAST': 0x00400000}
KIND = {0x00100000: 0, 0x00200000: 1, 0x00400000: 2}


def stop(why):
    sys.exit('build.py: ' + why)


def icon(folder):
    path = os.path.join(folder, 'icon.bin')
    if os.path.exists(path):
        data = open(path, 'rb').read()
    else:
        from PIL import Image
        import io
        source = Image.open(io.BytesIO(open(os.path.join(folder, 'icon.png'), 'rb').read())).convert('RGBA')
        data = b''
        for w in range(40, 80, 2):
            px = list(source.resize((w, w), Image.LANCZOS).getdata())
            data += b''.join(struct.pack('<H', (min(255, r + 3) >> 3) << 11 | (min(255, g + 1) >> 2) << 5 | min(255, b + 3) >> 3) for r, g, b, _ in px) + bytes(p[3] for p in px)
    if len(data) != ICON:
        stop('the icon has the wrong size')
    return data


def link(objects, out, bases):
    subprocess.check_call([GCC, '-nostartfiles', '-nostdlib', '-Wl,--gc-sections', '-Wl,--no-warn-rwx-segments', '-T', os.path.join(SDK, 'app.ld')]
                          + ['-Wl,--defsym=%s=0x%x' % b for b in bases.items()] + objects + ['-lm', '-lc', '-lgcc', '-o', out])
    elf = ELFFile(open(out, 'rb'))
    s = {n: elf.get_section_by_name(n) for n in ('.text', '.rodata', '.slowbss', '.fast', '.fastbss')}
    size = {n: x['sh_size'] if x else 0 for n, x in s.items()}
    data = lambda n: s[n].data() if s[n] and s[n]['sh_type'] == 'SHT_PROGBITS' else b''
    image, fast = data('.text') + data('.rodata'), data('.fast')
    at = bases['DATA'] + len(image)
    if size['.slowbss'] and s['.slowbss']['sh_addr'] != at or size['.fastbss'] and s['.fastbss']['sh_addr'] != bases['FAST'] + len(fast):
        stop('the parts of the program are not where they should be')
    entry = elf.get_section_by_name('.symtab').get_symbol_by_name('app_entry')[0]['st_value'] - bases['CODE']
    return image, size['.slowbss'], fast, size['.fastbss'], entry


def main():
    if len(sys.argv) < 2:
        stop(__doc__)
    folder = sys.argv[1]
    about = json.load(open(os.path.join(folder, 'app.json')))
    ident, name = about['id'], about['name']
    if not ident.isalnum() or len(ident) > 12 or not 0 < len(name) < 20:
        stop('id: up to 12 letters and digits, name: up to 19 letters')
    out = sys.argv[2] if len(sys.argv) > 2 else os.path.join(folder, 'build', ident + '.app')
    os.makedirs(os.path.dirname(os.path.abspath(out)), exist_ok=True)
    with tempfile.TemporaryDirectory() as tmp:
        jobs, objects = [], []
        for i, src in enumerate([os.path.join(folder, s) for s in about['sources']] + [os.path.join(SDK, 'runtime.c')]):
            obj = os.path.join(tmp, '%d.o' % i)
            objects.append(obj)
            jobs.append(subprocess.Popen([GCC, '-c', '-O2', '-std=gnu17', '-Wall', '-Werror', '-ffunction-sections', '-fdata-sections', '-fno-common', '-mlongcalls',
                                          '-I', SDK, '-I', folder, '-Wa,-I' + folder, src, '-o', obj]))
        if any([j.wait() for j in jobs]):
            sys.exit(1)
        a = link(objects, os.path.join(tmp, 'a'), BASES)
        b = link(objects, os.path.join(tmp, 'b'), {k: v + SHIFT[k] for k, v in BASES.items()})
    if [len(a[0]), a[1], len(a[2])] + list(a[3:]) != [len(b[0]), b[1], len(b[2])] + list(b[3:]):
        stop('the two versions differ in size')
    image, slow, fast, fastzero, entry = a
    one, two, addr = image + fast, b[0] + b[2], []
    for i in range(0, len(one), 4):
        x, y = struct.unpack_from('<I', one, i)[0], struct.unpack_from('<I', two, i)[0]
        if x == y:
            continue
        if y - x not in KIND:
            stop('an address at 0x%x cannot be corrected' % i)
        addr.append(i | KIND[y - x])
    if len(fast) + fastzero > FAST_MOST or len(image) + slow > SLOW_MOST:
        stop('too big: %d KB of fast memory (up to %d), %d KB of slow (up to %d)' % ((len(fast) + fastzero) >> 10, FAST_MOST >> 10, (len(image) + slow) >> 10, SLOW_MOST >> 10))
    body = one + struct.pack('<%dI' % len(addr), *addr)
    pic = icon(folder)
    head = struct.pack('<IHH16s20s4B13I', 0x50504147, 108, API, ident.encode(), name.encode(), *about.get('tint', [40, 40, 48, 168]), 1 if about.get('plain') else 0, about.get('version', 1),
                       len(pic), zlib.crc32(pic), len(image), slow, len(fast), fastzero, len(addr), entry, zlib.crc32(body), 0, 0) + bytes(4)
    head += struct.pack('<I', zlib.crc32(head))
    assert len(head) == 108
    with open(out, 'wb') as f:
        f.write(head + pic + body)
    print('%s: %d KB. In memory: %d KB program and constants, %d KB tables, %.1f KB fast; %d addresses' %
          (out, (len(head) + len(pic) + len(body)) >> 10, len(image) >> 10, slow >> 10, (len(fast) + fastzero) / 1024, len(addr)))


main()
