#!/bin/sh
# Regenerate everything git-ignored from the decrypted EBOOT: see tools/relift.py.
cd "$(dirname "$0")/.." && exec "${PYTHON:-python3}" tools/relift.py "$@"
