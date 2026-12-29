"""Compile src/ avec SGDK 2.11 et écrit la ROM Mega Drive (étape finale de setup.py).

usage : build.py DOSSIER_SGDK SORTIE.bin [--prefix m68k-elf-] [--check]
Les programmes de SGDK sont ceux de Windows : ailleurs, ils sont lancés avec Wine (variable WINE pour en choisir un autre).
--prefix : utiliser un compilateur 68000 installé dans le système. --check : compiler le moteur seul, sans les données ni la ROM.
À lancer depuis le dossier du projet.
"""
import os, shutil, struct, subprocess, sys

C = '-DSGDK_GCC -m68000 -O2 -Wall -Wextra -Wno-unused-parameter -fno-builtin -ffreestanding -fms-extensions ' \
    '-fomit-frame-pointer -fno-web -fno-gcse -fno-tree-loop-distribute-patterns -fno-lto'.split()
SOURCES = ('main', 'script', 'party', 'menu', 'battle', 'title', 'naming', 'sound', 'data')
ROM_MAX = 0x400000
if os.environ.get('MQ_TEST'): C.append('-DTEST_HOOK')


def tool(sgdk, prefix, name):
    if os.name == 'nt' and not prefix: return [os.path.normpath(sgdk + '/bin/' + name + '.exe')]
    return [prefix + name] if prefix else [os.environ.get('WINE') or 'wine', sgdk + '/bin/' + name + '.exe']


def run(cmd):
    print('+', ' '.join(cmd), flush=True)
    r = subprocess.run(cmd, stdin=subprocess.DEVNULL, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
    # les programmes Windows n'écrivent pas en UTF-8
    print(r.stdout.decode('utf-8', 'replace').replace('\r', ''), end='', flush=True)
    if r.returncode: sys.exit('command failed (code %d)' % r.returncode)


def finish(b):
    """Taille ronde (128 Ko), adresse de fin et somme de contrôle."""
    if b[0x100:0x104] != b'SEGA': sys.exit("the compiled ROM has no SEGA header")
    b = bytearray(b)
    b += bytes(-len(b) % 0x20000)
    if len(b) > ROM_MAX: sys.exit('the ROM is larger than 4 MB')
    b[0x1A4:0x1A8] = struct.pack('>I', len(b) - 1)
    b[0x18E:0x190] = struct.pack('>H', sum(struct.unpack('>%dH' % ((len(b) - 0x200) // 2), b[0x200:])) & 0xFFFF)
    return b


def build(sgdk, dest, prefix=None, check=False):
    sgdk = sgdk.replace('\\', '/')
    gcc, ld, objcopy = (tool(sgdk, prefix, n) for n in ('gcc', 'ld', 'objcopy'))
    if not prefix: gcc = gcc + ['-B' + sgdk + '/bin']
    inc = ['-Isrc', '-I' + sgdk + '/inc', '-I' + sgdk + '/res']
    shutil.rmtree('out/obj', ignore_errors=True)
    os.makedirs('out/obj')
    # src/boot/sega.s inclut out/rom_head.bin
    run(gcc + C + inc + ['-c', 'src/rom_head.c', '-o', 'out/obj/rom_head.o'])
    run(objcopy + ['-O', 'binary', '-j', '.rodata*', 'out/obj/rom_head.o', 'out/rom_head.bin'])
    if os.path.getsize('out/rom_head.bin') != 0x100: sys.exit('unexpected ROM header')
    asm = ['-x', 'assembler-with-cpp', '-Wa,--register-prefix-optional,--bitwise-or']
    run(gcc + C + asm + inc + ['-c', sgdk + '/src/boot/sega.s', '-o', 'out/obj/sega.o'])
    if not check: run(gcc + C + asm + inc + ['-c', 'src/data.s', '-o', 'out/obj/datas.o'])
    for n in SOURCES[:-1] if check else SOURCES: run(gcc + C + inc + ['-c', 'src/%s.c' % n, '-o', 'out/obj/%s.o' % n])
    if check: return
    run(ld + ['-T', sgdk + '/md.ld', '-nostdlib', '--gc-sections', '-Map', 'out/rom.map', '-o', 'out/rom.out'] +
        ['out/obj/%s.o' % n for n in ('sega',) + SOURCES + ('datas',)] + [sgdk + '/lib/libmd.a', sgdk + '/lib/libgcc.a'])
    run(objcopy + ['-O', 'binary', 'out/rom.out', 'out/rom.bin'])
    with open('out/rom.bin', 'rb') as f: b = finish(f.read())
    with open(dest, 'wb') as f: f.write(b)
    print('%s: %d KB' % (dest, len(b) // 1024))


if __name__ == '__main__':
    a = sys.argv[1:]
    prefix, check = None, '--check' in a
    if check: a.remove('--check')
    if '--prefix' in a:
        i = a.index('--prefix'); prefix = a[i + 1]; del a[i:i + 2]
    if len(a) != 2: sys.exit(__doc__)
    build(a[0], a[1], prefix, check)
