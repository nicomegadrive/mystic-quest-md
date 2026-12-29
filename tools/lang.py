"""Messages for the user: English, or French on a French system. MQ_LANG=en or MQ_LANG=fr forces one."""
import os, sys


def _french():
    v = os.environ.get('MQ_LANG')
    if v: return v.lower().startswith('fr')
    if sys.platform == 'win32':
        try:
            import ctypes
            return ctypes.windll.kernel32.GetUserDefaultUILanguage() & 0x3FF == 0x0C
        except (AttributeError, OSError): return False
    for k in ('LC_ALL', 'LC_MESSAGES', 'LANG'):
        if os.environ.get(k): return os.environ[k].lower().startswith('fr')
    return False


FRENCH = _french()


def tr(en, fr): return fr if FRENCH else en
