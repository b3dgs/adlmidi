#!/bin/bash
#
# Imports the sources of libADLMIDI that decoding needs from its git repository into
# third_party/libadlmidi.
#
# Usage: scripts/import-libadlmidi.sh <libADLMIDI tag>
#        (for example: scripts/import-libadlmidi.sh v1.6.2.1)
#
# The sources are copied unchanged. Kept: the synthesizer, the MIDI sequencer with its readers of
# every format, the WOPL bank reader, the OPL models, the embedded banks without the grey-zone ones
# (inst_db_no_grey.cpp, with the bank list it is built from and the notices of the banks), and the
# emulators the decoder offers: Nuked OPL3 (with the three other Nuked cores its build switch
# brings: Nuked OPL3 Fast, Nuked OPL2 Lite and Nuked CQM), DOSBox (OPL3 and OPL2) and Opal. Left out:
# the other emulators (Java OPL3, ESFMu, MAME, YMFM, the LLE cores, VPC), the outputs to hardware (DOS,
# serial port, Windows 9x proxy), the database with the grey-zone banks (inst_db.cpp), the bank
# files, the tools, the examples, the tests and the build files of libADLMIDI.
#
# Needs: git.

set -euo pipefail

if [ $# -ne 1 ]; then
  echo "usage: $0 <libADLMIDI tag>" >&2
  exit 2
fi

TAG="$1"
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
WORK="$(mktemp -d)"
trap 'rm -rf "${WORK}"' EXIT

echo "Fetching libADLMIDI ${TAG}"
git -c advice.detachedHead=false clone -q --depth 1 --branch "${TAG}" https://github.com/Wohlstand/libADLMIDI.git \
    "${WORK}/libadlmidi"
COMMIT="$(git -C "${WORK}/libadlmidi" rev-parse HEAD)"

SRC="${WORK}/libadlmidi"
DST="${ROOT}/third_party/libadlmidi"
rm -rf "${DST}"
mkdir -p "${DST}/include" "${DST}/src/chips" "${DST}/fm_banks"

# Notices, the public header, the list of the embedded banks and their notices.
cp "${SRC}/LICENSE" "${SRC}/LICENSE.GPL-3.txt" "${SRC}/LICENSE.LGPL-2.1.txt" "${SRC}/AUTHORS" "${SRC}/README.md" \
   "${SRC}/banks-no-grey.ini" "${DST}/"
cp "${SRC}/include/adlmidi.h" "${DST}/include/"
cp "${SRC}"/fm_banks_new/LICENSE-*.txt "${DST}/fm_banks/"

# The synthesizer and the sequencer.
for f in adlmidi.cpp adlmidi_load.cpp adlmidi_midiplay.cpp adlmidi_opl3.cpp adlmidi_private.cpp adlmidi_sequencer.cpp \
         inst_db_no_grey.cpp; do
  cp "${SRC}/src/${f}" "${DST}/src/"
done
cp "${SRC}"/src/*.h "${SRC}"/src/*.hpp "${SRC}"/src/*.tcc "${DST}/src/"
cp -r "${SRC}/src/midiseq" "${SRC}/src/wopl" "${SRC}/src/structures" "${DST}/src/"
mkdir -p "${DST}/src/models"
cp "${SRC}"/src/models/*.c "${SRC}"/src/models/*.h "${SRC}/src/models/LICENSE.txt" "${DST}/src/models/"

# The chip interface and the emulators kept.
CHIPS="${SRC}/src/chips"
cp "${CHIPS}/LICENSE.txt" "${CHIPS}/README.md" "${CHIPS}/opl_chip_base.h" "${CHIPS}/opl_chip_base.tcc" "${DST}/src/chips/"
for f in nuked_opl3 nuked_opl3_fast nuked_opl2 nuked_cqm dosbox_opl3 dosbox_opl2 opal_opl3; do
  cp "${CHIPS}/${f}.cpp" "${CHIPS}/${f}.h" "${DST}/src/chips/"
done
cp -r "${CHIPS}/common" "${CHIPS}/nuked" "${CHIPS}/nuked_fast" "${CHIPS}/nuked_cqm" "${CHIPS}/dosbox" "${DST}/src/chips/"
mkdir -p "${DST}/src/chips/opal"
cp "${CHIPS}/opal/LICENSE.txt" "${CHIPS}/opal/opal.c" "${CHIPS}/opal/opal.h" "${DST}/src/chips/opal/"
# A generator script of the Nuked Fast tables, not part of the build.
rm -f "${DST}/src/chips/nuked_fast/gen_logsin.py"

printf '%s %s\n' "${TAG}" "${COMMIT}" > "${DST}/REVISION"

echo "Imported libADLMIDI ${TAG} (${COMMIT})"
