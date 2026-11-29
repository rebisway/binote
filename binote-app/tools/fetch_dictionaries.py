# Binote - www.rebisway.com - contact@rebisway.com
# Copyright (C) 2026 Thomas Gourgnier
# SPDX-License-Identifier: AGPL-3.0-or-later
#
# Same as fetch-dictionaries.ps1 (keep the two lists identical), for the systems without PowerShell: downloads the Hunspell
# dictionaries of LibreOffice and their licenses into the folder given as argument. The files already there are kept. The
# dictionaries in ISO 8859 are converted to UTF-8. A failure is a warning, never an error.
#
#   python3 fetch_dictionaries.py ../build-linux/dict

import os
import re
import sys
import urllib.request

BASE = 'https://raw.githubusercontent.com/LibreOffice/dictionaries/master'

# Folder of the repository, name of the files, name given here, encoding of the files
DICTIONARIES = [
    ('en', 'en_US', 'en_US', 'utf-8'),
    ('en', 'en_GB', 'en_GB', 'utf-8'),
    ('es', 'es_ES', 'es_ES', 'utf-8'),
    ('es', 'es_AR', 'es_AR', 'utf-8'),
    ('de', 'de_DE_frami', 'de_DE', 'iso-8859-1'),
    ('it_IT', 'it_IT', 'it_IT', 'utf-8'),
    ('pt_BR', 'pt_BR', 'pt_BR', 'utf-8'),
    ('pt_PT', 'pt_PT', 'pt_PT', 'utf-8'),
    ('pl_PL', 'pl_PL', 'pl_PL', 'iso-8859-2'),
    ('cs_CZ', 'cs_CZ', 'cs_CZ', 'utf-8'),
    ('ru_RU', 'ru_RU', 'ru_RU', 'utf-8'),
]

# Folder, file, name of the copy
LICENSES = [
    ('en', 'README_en_US.txt', 'en_US-README.txt'),
    ('en', 'README_en_GB.txt', 'en_GB-README.txt'),
    ('en', 'license.txt', 'en-LICENSE.txt'),
    ('es', 'README_hunspell_es.txt', 'es-README.txt'),
    ('es', 'LICENSE.md', 'es-LICENSE.md'),
    ('de', 'README_de_DE_frami.txt', 'de_DE-README.txt'),
    ('de', 'COPYING_GPLv2', 'de_DE-COPYING_GPLv2.txt'),
    ('de', 'COPYING_GPLv3', 'de_DE-COPYING_GPLv3.txt'),
    ('it_IT', 'README_it_IT.txt', 'it_IT-README.txt'),
    ('pt_BR', 'README_pt_BR.txt', 'pt_BR-README.txt'),
    ('pt_PT', 'README_pt_PT.txt', 'pt_PT-README.txt'),
    ('pt_PT', 'LICENSES.txt', 'pt_PT-LICENSES.txt'),
    ('pl_PL', 'README_pl_PL.txt', 'pl_PL-README.txt'),
    ('cs_CZ', 'README_en.txt', 'cs_CZ-README.txt'),
    ('ru_RU', 'README_ru_RU.txt', 'ru_RU-README.txt'),
]


def download(folder, name):
    with urllib.request.urlopen('%s/%s/%s' % (BASE, folder, name), timeout=60) as answer:
        return answer.read()


def write(path, data):
    # through a temporary file: an interrupted build leaves no half file
    with open(path + '.part', 'wb') as f:
        f.write(data)
    os.replace(path + '.part', path)


def main(output):
    licenses = os.path.join(output, 'licenses')
    os.makedirs(licenses, exist_ok=True)
    for folder, source, name, encoding in DICTIONARIES:
        dic = os.path.join(output, name + '.dic')
        aff = os.path.join(output, name + '.aff')
        if os.path.exists(dic) and os.path.exists(aff):
            continue
        try:
            aff_text = download(folder, source + '.aff').decode(encoding).lstrip('\ufeff')
            dic_text = download(folder, source + '.dic').decode(encoding).lstrip('\ufeff')
            # The dictionary is now UTF-8
            aff_text, count = re.subn(r'(?m)^SET[ \t]+\S+', 'SET UTF-8', aff_text, count=1)
            if not count:
                aff_text = 'SET UTF-8\n' + aff_text
            write(aff, aff_text.encode('utf-8'))
            write(dic, dic_text.encode('utf-8'))
            print('Dictionary %s downloaded' % name)
        except Exception as error:
            print('warning: dictionary %s: %s' % (name, error), file=sys.stderr)
    for folder, name, copy in LICENSES:
        target = os.path.join(licenses, copy)
        if os.path.exists(target):
            continue
        try:
            write(target, download(folder, name))
        except Exception as error:
            print('warning: license %s: %s' % (copy, error), file=sys.stderr)


if __name__ == '__main__':
    if len(sys.argv) != 2:
        sys.exit('usage: fetch_dictionaries.py output-folder')
    try:
        main(sys.argv[1])
    except OSError as error:
        print('warning: dictionaries: %s' % error, file=sys.stderr)
