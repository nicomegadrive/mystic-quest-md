"""Fabrique la ROM Mega Drive à partir de la ROM Super Nintendo : vérifie, télécharge ce qui manque, convertit, compile.
Lancé par setup.bat (Windows) et setup.sh (Linux). Python 3.10 ou plus ; bibliothèque standard uniquement."""
import argparse, os, shutil, subprocess, sys, tempfile, time
from lang import tr
import fetch, rom_check

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
WINDOWS = os.name == 'nt'
NAME = 'mystic_quest_md.bin'
LOG = os.path.join(ROOT, 'out', 'setup.log')
SGDK_FILES = ['bin/%s.exe' % n for n in ('gcc', 'cc1', 'as', 'ld', 'objcopy')] + ['md.ld', 'lib/libmd.a', 'lib/libgcc.a', 'inc/genesis.h', 'src/boot/sega.s']
SETUP = 'setup.bat' if WINDOWS else './setup.sh'
STEPS = 5
used = False                                    # le journal a-t-il servi pendant cette étape ?


def options():
    p = argparse.ArgumentParser(prog=SETUP, add_help=False, usage='%(prog)s [ROM] [options]', description=tr(
        'Builds a Mega Drive / Genesis ROM from your own Final Fantasy Mystic Quest (USA) Super Nintendo ROM.',
        'Fabrique une ROM Mega Drive à partir de votre ROM Super Nintendo de Final Fantasy Mystic Quest (USA).'))
    a = p.add_argument
    a('rom', nargs='?', metavar='ROM', help=tr('your .sfc or .smc file; by default, the one found in this folder', 'votre fichier .sfc ou .smc ; par défaut, celui trouvé dans ce dossier'))
    a('-h', '--help', action='help', help=tr('show this help', 'affiche cette aide'))
    a('-y', '--yes', action='store_true', help=tr('do not ask before downloading', 'ne pas demander avant de télécharger'))
    a('-v', '--verbose', action='store_true', help=tr('show everything (otherwise: out/setup.log)', 'tout afficher (sinon : out/setup.log)'))
    a('--sgdk', metavar=tr('FOLDER', 'DOSSIER'), help=tr('use this SGDK 2.11 instead of downloading one', "utiliser ce SGDK 2.11 au lieu d'en télécharger un"))
    a('--prefix', help=tr('use a 68000 GCC from your system (for example m68k-elf-)', 'utiliser un GCC 68000 du système (par exemple m68k-elf-)'))
    a('--system-python', action='store_true', help=tr('use the numpy and Pillow of your own Python', 'utiliser numpy et Pillow de votre propre Python'))
    a('--png', action='store_true', help=tr('also draw every area in out/zones/', 'dessiner aussi chaque zone dans out/zones/'))
    a('--force', action='store_true', help=tr('try even if the ROM is not the expected one', "essayer même si la ROM n'est pas celle attendue"))
    a('--check', action='store_true', help=tr('only install the tools and test the compiler; needs no ROM', 'installer seulement les outils et essayer le compilateur ; sans ROM'))
    return p.parse_args()


def color(n, s): return '\x1b[%dm%s\x1b[0m' % (n, s) if TTY else s


def log(s):
    with open(LOG, 'a', encoding='utf-8', errors='replace') as f: f.write(s + '\n')


def step(n, s):
    global used
    used = False
    print('\n' + color(36, '[%d/%d] %s' % (n, STEPS, s)), flush=True); log('\n==== [%d/%d] %s ====' % (n, STEPS, s))


def ok(s): print('  ' + color(32, 'OK: ' + s), flush=True)


def fail(s):
    if used and not opt.verbose:
        print('  ' + color(33, tr('last lines of ', 'dernières lignes de ') + LOG))
        with open(LOG, encoding='utf-8', errors='replace') as f: tail = f.read().splitlines()[-30:]
        for l in tail: print('    ' + l)
        if WINDOWS and any(w in '\n'.join(tail) for w in ('PermissionError', 'Permission denied', 'Access is denied', 'WinError 5', 'WinError 32')):
            print(tr('  A file could not be written. If this folder is synced (OneDrive, Dropbox...) or scanned by an antivirus,\n  move it somewhere plain such as C:\\mystic-quest-md and run setup again.',
                     "  Un fichier n'a pas pu être écrit. Si ce dossier est synchronisé (OneDrive, Dropbox...) ou surveillé par un antivirus,\n  déplacez-le dans un endroit simple comme C:\\mystic-quest-md et relancez."))
    print('\n' + color(31, tr('FAILED: ', 'ÉCHEC : ') + s)); print(tr('Log: ', 'Journal : ') + LOG)
    sys.exit(1)


def run(cmd, cwd=ROOT, env=None):
    """Lance un programme, sa sortie dans le journal ; vrai s'il a réussi."""
    global used
    used = True
    log('+ ' + ' '.join(cmd))
    try: p = subprocess.Popen(cmd, cwd=cwd, env=env, stdin=subprocess.DEVNULL, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
    except OSError as e: log(str(e)); return False
    with p.stdout:
        for l in p.stdout:
            l = l.decode('utf-8', 'replace').rstrip()
            log(l)
            if opt.verbose: print('    ' + l, flush=True)
    return p.wait() == 0


def quiet(cmd):
    try: return subprocess.run(cmd, stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL).returncode == 0
    except OSError: return False


def find_rom():
    work = os.path.join(ROOT, 'out', 'rom.sfc')
    found = [opt.rom] if opt.rom else sorted(os.path.join(ROOT, f) for f in os.listdir(ROOT) if f.lower().endswith(('.sfc', '.smc')))
    if opt.rom and not os.path.isfile(opt.rom): fail(tr('ROM not found: ', 'ROM introuvable : ') + opt.rom)
    for path in found:
        with open(path, 'rb') as f: data = f.read()
        err, warn = rom_check.check(data)
        name = os.path.basename(path)
        if err and not opt.force:
            if opt.rom: fail('%s: %s' % (name, err[0]))
            print(tr('  %s ignored: %s', '  %s ignorée : %s') % (name, err[0])); continue
        for w in err + warn: print('  ' + color(33, tr('WARNING: ', 'ATTENTION : ') + w))
        with open(work, 'wb') as f: f.write(rom_check.headerless(data))
        ok('ROM: ' + name)
        return work
    fail(tr('no Final Fantasy Mystic Quest (USA) ROM in this folder.\n  Copy your .sfc or .smc file here, %s',
            'aucune ROM américaine de Final Fantasy Mystic Quest dans ce dossier.\n  Copiez votre fichier .sfc ou .smc ici, %s') %
         (tr('or drop it onto setup.bat.', 'ou déposez-le sur setup.bat.') if WINDOWS else tr('or run: ./setup.sh /path/to/rom.sfc', 'ou lancez : ./setup.sh /chemin/vers/rom.sfc')))


def find_wine():
    """Hors de Windows, les programmes de SGDK se lancent avec Wine."""
    if WINDOWS or opt.prefix: return
    for w in (os.environ.get('WINE'), 'wine', '/opt/wine-stable/bin/wine', '/opt/wine-staging/bin/wine', '/opt/wine-devel/bin/wine'):
        if w and shutil.which(w): os.environ['WINE'] = shutil.which(w); break
    else: fail(tr('Wine is missing. Mint / Ubuntu / Debian:  sudo apt install wine', 'il manque Wine. Mint / Ubuntu / Debian :  sudo apt install wine'))
    os.environ.setdefault('WINEDEBUG', '-all'); os.environ.setdefault('WINEDLLOVERRIDES', 'mscoree,mshtml=')


def is_sgdk(d): return all(os.path.isfile(os.path.join(d, f)) for f in SGDK_FILES)


def find_sgdk():
    """(dossier, faut-il le télécharger)"""
    if opt.sgdk:
        if not is_sgdk(opt.sgdk): fail(tr('"%s" is not an SGDK folder with its programs (bin/gcc.exe...)', "« %s » n'est pas un SGDK avec ses programmes (bin/gcc.exe...)") % opt.sgdk)
        return os.path.abspath(opt.sgdk), False
    for d in ('sgdk', '../ff6gen-linux/sgdk', '../sgdk'):       # le nôtre, sinon celui de ff6gen à côté
        d = os.path.normpath(os.path.join(ROOT, d))
        if is_sgdk(d) and (d == os.path.join(ROOT, 'sgdk') or fetch.bin_digest(os.path.join(d, 'bin')) == fetch.SGDK_BIN_SHA256): return d, False
    return os.path.join(ROOT, 'sgdk'), True


def venv_python(): return os.path.join(ROOT, 'out', 'venv', 'Scripts' if WINDOWS else 'bin', 'python.exe' if WINDOWS else 'python')


def compile_rom(python, sgdk):
    env = dict(os.environ)
    args = (['--prefix', opt.prefix] if opt.prefix else []) + (['--check'] if opt.check else [])
    if WINDOWS:
        # des chemins relatifs : le nom du dossier peut alors contenir espaces et accents
        tmp = os.path.join('out', 'tmp')
        os.makedirs(os.path.join(ROOT, tmp), exist_ok=True)
        env.update(TMP=tmp, TEMP=tmp, TMPDIR=tmp)
        try: short = os.path.relpath(sgdk, ROOT)
        except ValueError: short = sgdk         # sur un autre disque
        return run([python, os.path.join('tools', 'build.py'), short, NAME] + args, env=env)
    # Wine : liens temporaires au nom simple, pour la même raison
    links = tempfile.mkdtemp(prefix='mqmd.', dir='/tmp')
    try:
        os.symlink(ROOT, links + '/mq'); os.symlink(sgdk, links + '/sgdk')
        return run([python, 'tools/build.py', links + '/sgdk', NAME] + args, cwd=links + '/mq', env=env)
    finally:
        for n in ('mq', 'sgdk'):
            if os.path.islink(links + '/' + n): os.unlink(links + '/' + n)
        os.rmdir(links)


def main():
    step(1, tr('Checking your system and your ROM', 'Vérification du système et de la ROM') if not opt.check else tr('Checking your system', 'Vérification du système'))
    find_wine()
    if opt.prefix and not shutil.which(opt.prefix + 'gcc'): fail(tr('%sgcc not found', '%sgcc est introuvable') % opt.prefix)
    rom = None if opt.check else find_rom()
    sgdk, need_sgdk = find_sgdk()
    python = sys.executable if opt.system_python else venv_python()
    need_libs = not quiet([python, '-c', 'import numpy, PIL'])
    if opt.system_python and need_libs: fail(tr('--system-python: numpy or Pillow is missing', '--system-python : numpy ou Pillow manque'))
    plan = []
    if need_libs: plan.append(tr('numpy and Pillow (pip, about 20 MB) into out/venv', 'numpy et Pillow (pip, environ 20 Mo) dans out/venv'))
    if need_sgdk: plan.append(tr('SGDK 2.11 (github.com, about 75 MB) into sgdk/', 'SGDK 2.11 (github.com, environ 75 Mo) dans sgdk/'))
    if plan:
        print(tr('  To download and install in this folder (nothing goes into your system):', "  À télécharger et installer dans ce dossier (rien n'est installé dans le système) :"))
        for l in plan: print('    - ' + l)
        if not opt.yes:
            try: a = input(tr('  Go ahead? [Y/n] ', '  On y va ? [O/n] '))
            except EOFError: a = 'n'
            if a.strip().lower().startswith('n'): fail(tr('nothing was downloaded', "rien n'a été téléchargé"))

    step(2, tr('Python, numpy and Pillow', 'Python, numpy et Pillow'))
    if not opt.system_python and not quiet([python, '-c', 'import pip']):
        shutil.rmtree(os.path.join(ROOT, 'out', 'venv'), ignore_errors=True)
        if not run([sys.executable, '-m', 'venv', os.path.join('out', 'venv')]):
            shutil.rmtree(os.path.join(ROOT, 'out', 'venv'), ignore_errors=True)
            fail(tr('could not create out/venv', 'création de out/venv impossible') + ('' if WINDOWS else ' (sudo apt install python3-venv)'))
    if need_libs and not (run([python, '-m', 'pip', 'install', 'numpy', 'pillow']) and quiet([python, '-c', 'import numpy, PIL'])):
        fail(tr('pip could not install numpy and Pillow (internet connection?)', "pip n'a pas pu installer numpy et Pillow (connexion ?)"))
    ok(subprocess.run([python, '-c', 'import sys, numpy, PIL; print("Python", sys.version.split()[0], "- numpy", numpy.__version__, "- Pillow", PIL.__version__)'],
                      stdout=subprocess.PIPE).stdout.decode().strip())

    step(3, tr('SGDK 2.11, the Mega Drive compiler', 'SGDK 2.11, le compilateur Mega Drive'))
    if need_sgdk:
        try: fetch.sgdk(sgdk)
        except OSError as e: fail(tr('SGDK could not be installed: ', "SGDK n'a pas pu être installé : ") + str(e))
        except SystemExit as e: fail(str(e))
    ok(sgdk)

    if opt.check:
        step(4, tr('Testing the compiler', 'Essai du compilateur'))
        if not compile_rom(python, sgdk): fail(tr('the compiler does not work here', 'le compilateur ne fonctionne pas ici'))
        ok(tr('everything works, only your ROM is missing', 'tout fonctionne, il ne manque que votre ROM'))
        return
    step(4, tr('Converting the data of your ROM (about a minute)', 'Conversion des données de votre ROM (une minute environ)'))
    if not run([python, os.path.join('tools', 'convert.py'), os.path.join('out', 'rom.sfc')] + (['--png'] if opt.png else [])):
        fail(tr('the conversion failed', 'la conversion a échoué'))
    ok(tr('maps, characters, scripts, monsters, music and sounds converted', 'cartes, personnages, scripts, monstres, musiques et bruitages convertis'))

    step(5, tr('Compiling the Mega Drive ROM (about a minute)', 'Compilation de la ROM Mega Drive (une minute environ)'))
    if not compile_rom(python, sgdk): fail(tr('the compilation failed', 'la compilation a échoué'))
    dest = os.path.join(ROOT, NAME)
    print('\n' + color(32, tr('Done: %s (%d KB)', 'Terminé : %s (%d Ko)') % (dest, os.path.getsize(dest) // 1024)))
    print(tr('Open it in BlastEm, Ares or Genesis Plus GX, or copy it to a flash cartridge. Please do not share this ROM.',
             'À ouvrir dans BlastEm, Ares ou Genesis Plus GX, ou à copier sur une cartouche flash. Ne partagez pas cette ROM.'))


if __name__ == '__main__':
    os.environ['PYTHONUTF8'] = '1'
    opt = options()
    if opt.rom: opt.rom = os.path.abspath(opt.rom)
    TTY = sys.stdout.isatty()
    if WINDOWS and TTY: os.system('')           # active les couleurs de la console
    try:
        os.makedirs(os.path.join(ROOT, 'out'), exist_ok=True)
        log('\n######## setup %s ########' % time.strftime('%F %T' if not WINDOWS else '%Y-%m-%d %H:%M:%S'))
    except OSError as e: sys.exit(tr('cannot write in ', "impossible d'écrire dans ") + ROOT + ' : ' + str(e))
    try: main()
    except KeyboardInterrupt: sys.exit('\n' + tr('Stopped.', 'Arrêté.'))
