"""Est-ce la bonne ROM ? Sans numpy, pas encore installé à ce moment."""
from lang import tr


def check(data):
    """(erreurs, remarques) : est-ce la ROM américaine de Mystic Quest, non modifiée ?"""
    if len(data) % 0x8000 == 512: data = data[512:]
    if len(data) != 0x80000 or data[0x7FC0:0x7FD5].strip()[:15] != b'FF MYSTIC QUEST':
        return [tr("this is not the Super Nintendo ROM of Final Fantasy Mystic Quest (512 KB)",
                   "ce n'est pas la ROM Super Nintendo de Final Fantasy Mystic Quest (512 Ko)")], []
    err, warn = [], []
    if data[0x7FD9] != 1:
        err.append(tr("this is not the North American version (country code %d instead of 1): its data is laid out differently",
                      "ce n'est pas la version américaine (code pays %d au lieu de 1) : les données n'y sont pas rangées pareil") % data[0x7FD9])
    if sum(data) & 0xFFFF != data[0x7FDE] | data[0x7FDF] << 8:
        warn.append(tr("the checksum is wrong: this ROM is modified (translation, hack) or badly dumped, and the result may be damaged",
                       "la somme de contrôle est fausse : ROM modifiée (traduction, hack) ou mal copiée, le résultat peut être abîmé"))
    return err, warn


def headerless(data): return data[512:] if len(data) % 0x8000 == 512 else data
