#!/bin/bash
# Compares the inference engine in common/nn with TensorFlow Lite Micro, layer by layer.
#
#   ./run.sh <clone of tflite-micro> <clone of flatbuffers> [work folder]
#
# The work folder defaults to "out" next to this script. Needs bash, a C compiler, a C++17 compiler and
# git. Nothing here is needed to build the firmware. See README.md in this folder.
#
# Steps
#   1. build TensorFlow Lite Micro twice, with single and with double rounding (build.sh)
#   2. write the three test inputs that are stored in the model file
#   3. run both builds on each input and keep the output of every operator
#   4. run the engine on the same inputs and compare every value of every layer (compare.c)

set -euo pipefail

if [ $# -lt 2 ]; then
  sed -n '2,5p' "$0" | sed 's/^# \{0,1\}//'
  exit 2
fi

HERE="$(cd "$(dirname "$0")" && pwd)"
ROOT="$(cd "$HERE/../.." && pwd)"
TFLM="$(cd "$1" && pwd)"
FLATBUFFERS="$(cd "$2" && pwd)"
WORK="${3:-$HERE/out}"
mkdir -p "$WORK"
WORK="$(cd "$WORK" && pwd)"
CC="${CC:-cc}"
MODEL="$TFLM/tensorflow/lite/micro/models/person_detect.tflite"

[ -f "$MODEL" ] || { echo "run.sh: $MODEL not found" >&2; exit 1; }

export TFLM FLATBUFFERS WORK
"$HERE/build.sh"

echo "== compare: the engine of this repository, scalar kernels and Helium kernels through their C models"
"$CC" -std=c99 -O2 -Wall -Wextra -DHOST_BUILD -DHOST_MVE_EMULATION \
  -I"$ROOT/common" -I"$ROOT/apps/person_detect" \
  "$HERE/compare.c" "$ROOT/common/nn/nn.c" "$ROOT/apps/person_detect/model_person.c" \
  -o "$WORK/compare" -lm

"$WORK/compare" inputs "$WORK"

echo "== TensorFlow Lite Micro runs"
status=0
for mode in double single; do
  for n in 0 1 2; do
    out="$WORK/tflm_${mode}_input_$n"
    rm -rf "$out"
    if "$WORK/tflm_ref_$mode" "$MODEL" "$WORK/input_$n.raw" "$out" > "$out.log" 2>&1; then
      printf '  %-7s rounding, input %d: %s, %s\n' "$mode" "$n" \
        "$(grep 'final output values' "$out.log" | sed 's/^ *//' | tr -s ' ')" \
        "$(grep '^overall' "$out.log")"
    else
      printf '  %-7s rounding, input %d: FAILED, see %s\n' "$mode" "$n" "$out.log"
      status=1
    fi
  done
done
[ "$status" = "0" ] || exit 1

echo "== layer by layer"
"$WORK/compare" check "$WORK"
