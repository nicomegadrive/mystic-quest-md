"""Télécharge et installe SGDK (bibliothèque standard uniquement : ni curl, ni unzip, ni 7z). Cache : out/dl. Utilisé par setup.py."""
import hashlib, os, shutil, sys, time, urllib.request, zipfile
from lang import tr

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
CACHE = os.path.join(ROOT, 'out', 'dl')
SGDK_URL = 'https://codeload.github.com/Stephane-D/SGDK/zip/refs/tags/v2.11'
# Empreinte de l'ensemble des .exe et .dll de SGDK 2.11 (identiques à ceux de sgdk211.7z)
SGDK_BIN_SHA256 = '4a06dc888f3623c514dfe4d4d700532a46b315ca6ab167dc185260810d58a88a'


def download(url, name):
    """Télécharge dans le cache ; un fichier incomplet n'y porte jamais son nom définitif."""
    os.makedirs(CACHE, exist_ok=True)
    dest = os.path.join(CACHE, name)
    if os.path.exists(dest) and zipfile.is_zipfile(dest):
        return dest
    part = dest + '.part'
    tty = sys.stderr.isatty()
    for attempt in range(3):
        try:
            with urllib.request.urlopen(url, timeout=60) as r, open(part, 'wb') as f:
                total, got = int(r.headers.get('Content-Length') or 0), 0
                while chunk := r.read(1 << 18):
                    f.write(chunk)
                    got += len(chunk)
                    if tty:
                        of = ' / %.0f' % (total / 1e6) if total else ''
                        print('\r    %s: %.0f%s MB ' % (name, got / 1e6, of), end='', file=sys.stderr)
            if tty: print(file=sys.stderr)
            if total and got != total: raise OSError(tr('incomplete file (%d bytes out of %d)', 'fichier incomplet (%d octets sur %d)') % (got, total))
            if not zipfile.is_zipfile(part): raise OSError(tr("the file received is not a zip archive", "le fichier reçu n'est pas une archive zip"))
            os.replace(part, dest)
            return dest
        except OSError as e:
            if tty: print(file=sys.stderr)
            print(tr('    attempt %d: %s', '    essai %d : %s') % (attempt + 1, e), file=sys.stderr)
            time.sleep(2)
    sys.exit(tr('could not download ', 'téléchargement impossible : ') + url)


def unpack(archive, dest, keep=None):
    """Extrait sans le dossier racine de l'archive, en gardant la date des fichiers (make s'en sert)."""
    base = os.path.realpath(dest)
    with zipfile.ZipFile(archive) as z:
        for i in z.infolist():
            rel = i.filename.split('/', 1)[1] if '/' in i.filename else i.filename
            if not rel or i.is_dir() or (keep and not keep(rel)): continue
            p = os.path.realpath(os.path.join(base, rel))
            if not p.startswith(base + os.sep): sys.exit(tr('unsafe path in %s: %s', 'chemin refusé dans %s : %s') % (archive, i.filename))
            os.makedirs(os.path.dirname(p), exist_ok=True)
            with z.open(i) as s, open(p, 'wb') as f: shutil.copyfileobj(s, f)
            t = time.mktime(i.date_time + (0, 0, -1))
            os.utime(p, (t, t))


def fresh(dest):
    tmp = dest.rstrip('/\\') + '.tmp'
    shutil.rmtree(tmp, ignore_errors=True)
    os.makedirs(tmp)
    return tmp


def commit(tmp, dest):
    shutil.rmtree(dest, ignore_errors=True)
    for i in range(20):                         # Windows : l'antivirus garde parfois les nouveaux .exe ouverts un instant
        try: os.replace(tmp, dest); return
        except PermissionError:
            if i == 19: raise
            time.sleep(1)


def bin_digest(d):
    h = hashlib.sha256()
    for n in sorted(os.listdir(d)):
        if n.endswith(('.exe', '.dll')):
            with open(os.path.join(d, n), 'rb') as f: h.update(('%s %s\n' % (n, hashlib.sha256(f.read()).hexdigest())).encode())
    return h.hexdigest()


def sgdk(dest):
    arc, tmp = download(SGDK_URL, 'sgdk-2.11.zip'), fresh(dest)
    top = ('common.mk', 'makefile.gen', 'makelib.gen', 'md.ld', 'license.txt', 'COPYING.RUNTIME')
    unpack(arc, tmp, lambda p: p in top or p.split('/')[0] in ('bin', 'inc', 'lib', 'res', 'src'))
    if bin_digest(os.path.join(tmp, 'bin')) != SGDK_BIN_SHA256:
        os.remove(arc)
        sys.exit(tr("these SGDK programs are not those of the official 2.11 release: archive deleted, run setup again",
                    "les programmes de SGDK ne sont pas ceux de la version 2.11 officielle : archive supprimée, relancez l'installation"))
    commit(tmp, dest)

