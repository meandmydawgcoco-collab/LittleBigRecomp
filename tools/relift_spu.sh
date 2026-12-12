#!/bin/sh
# Lift every SPU program LittleBigPlanet runs into src/spu_gen: see tools/relift.py.
cd "$(dirname "$0")/.." && exec "${PYTHON:-python3}" tools/relift.py spu
