"""Makes the files of a release out of a finished build: python tools/release.py <build folder> <out folder>
launcher.txt is what boards read to see whether there is something new. See main/release.c and main/net.c."""
import hashlib, os, re, subprocess, sys
build, out = sys.argv[1:3]
here = os.path.dirname(os.path.abspath(__file__)) + '/../'
read = lambda f: open(here + f).read().strip()
version, number = read('version.txt'), int(read('build.txt'))
assert re.fullmatch(r'\d{1,2}\.\d{1,3}\.\d{1,3}', version), 'version.txt: three numbers, like 1.0.0'
notes = [l.strip() for l in open(here + 'notes.txt') if l.strip()]
assert len(notes) <= 4 and all(len(n) < 40 and n.isascii() for n in notes), 'at most four notes of 39 plain letters'
app = open(build + '/glass_os.bin', 'rb').read()
assert app[48:80].rstrip(b'\0') == f'{number} {version}'.encode(), 'the build has another version'
assert len(app) <= 0x7F0000, 'too big for its half of the flash memory'
os.makedirs(out, exist_ok=True)
name = f'{out}/glass-launcher-{version}'
open(name + '-update.bin', 'wb').write(app)
part = lambda f, *a: subprocess.run([sys.executable, '-m', 'esptool', '--chip', 'esp32s3', 'merge_bin', '-o', f, *a], check=True, stdout=subprocess.DEVNULL)
start = ['0x0', build + '/bootloader/bootloader.bin', '0x8000', build + '/partition_table/partition-table.bin']
part(name + '-start.bin', *start)
part(name + '.bin', *start, '0x10000', build + '/glass_os.bin')
assert os.path.getsize(name + '-start.bin') <= 0x9000, 'would overwrite the settings'
open(out + '/launcher.txt', 'w').write(f'version {number}\nname {version}\nsize {len(app)}\nsha256 {hashlib.sha256(app).hexdigest()}\n' + ''.join(f'note {n}\n' for n in notes))
print(open(out + '/launcher.txt').read())
