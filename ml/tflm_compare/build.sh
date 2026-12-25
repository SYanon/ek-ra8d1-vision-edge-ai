#!/bin/bash
# Builds the PC program tflm_ref from the TensorFlow Lite Micro sources, twice.
#
#   TFLM=<clone of tflite-micro> FLATBUFFERS=<clone of flatbuffers> WORK=<folder> ./build.sh
#
#   $WORK/tflm_ref_single   the default of TensorFlow Lite Micro, single rounding
#   $WORK/tflm_ref_double   the same sources with -DTFLITE_SINGLE_ROUNDING=0, double rounding
#
# Only the reference kernels in plain C++ are compiled, with no optimised kernels and without the build
# system of TensorFlow Lite Micro. run.sh calls this script.
#
# More settings, all optional
#   CXX    C++ compiler, default clang++
#   JOBS   compiler processes at a time, default the number of processors
#   OPT    optimisation flag, default -O2

set -euo pipefail

HERE="$(cd "$(dirname "$0")" && pwd)"
: "${TFLM:?set TFLM to the folder of the tflite-micro clone}"
: "${FLATBUFFERS:?set FLATBUFFERS to the folder of the flatbuffers clone}"
: "${WORK:?set WORK to a folder for the build results}"
CXX="${CXX:-clang++}"
JOBS="${JOBS:-$(sysctl -n hw.ncpu 2>/dev/null || nproc 2>/dev/null || echo 4)}"
OPT="${OPT:--O2}"

# -ffp-contract=off keeps the floating point arithmetic that derives the multipliers free of fused
# multiply-add, so the result does not depend on the processor of the PC.
FLAGS="-std=c++17 $OPT -ffp-contract=off -DTF_LITE_STATIC_MEMORY -Wall -Wextra -Wno-unused-parameter"

M=tensorflow/lite/micro
SOURCES="
$M/debug_log.cc
$M/flatbuffer_conversions.cc
$M/flatbuffer_utils.cc
$M/memory_helpers.cc
$M/micro_allocation_info.cc
$M/micro_allocator.cc
$M/micro_common.cc
$M/micro_context.cc
$M/micro_interpreter.cc
$M/micro_interpreter_context.cc
$M/micro_interpreter_graph.cc
$M/micro_log.cc
$M/micro_op_resolver.cc
$M/micro_resource_variable.cc
$M/micro_utils.cc
$M/arena_allocator/non_persistent_arena_buffer_allocator.cc
$M/arena_allocator/persistent_arena_buffer_allocator.cc
$M/arena_allocator/single_arena_buffer_allocator.cc
$M/memory_planner/greedy_memory_planner.cc
$M/memory_planner/linear_memory_planner.cc
$M/kernels/kernel_util.cc
$M/kernels/conv.cc
$M/kernels/conv_common.cc
$M/kernels/depthwise_conv.cc
$M/kernels/depthwise_conv_common.cc
$M/kernels/pooling.cc
$M/kernels/pooling_common.cc
$M/kernels/reshape.cc
$M/kernels/reshape_common.cc
$M/kernels/softmax.cc
$M/kernels/softmax_common.cc
$M/kernels/internal/common.cc
$M/kernels/internal/portable_tensor_utils.cc
$M/kernels/internal/quantization_util.cc
$M/kernels/internal/tensor_ctypes.cc
"

die() { echo "build.sh: $*" >&2; exit 1; }

[ -f "$TFLM/$M/micro_interpreter.h" ] || die "no tflite-micro clone at $TFLM"
[ -f "$FLATBUFFERS/include/flatbuffers/flatbuffers.h" ] || die "no flatbuffers clone at $FLATBUFFERS"
[ -f "$TFLM/signal/micro/kernels/rfft.h" ] || die "the folder signal/micro/kernels is missing in $TFLM"

TFLM_COMMIT="$(git -C "$TFLM" rev-parse HEAD 2>/dev/null || echo unknown)"
FB_COMMIT="$(git -C "$FLATBUFFERS" rev-parse HEAD 2>/dev/null || echo unknown)"
FB_TAG="$(git -C "$FLATBUFFERS" describe --tags --exact-match 2>/dev/null || echo untagged)"

# build_variant <name> <extra compiler flag or ""> <text for the report>
build_variant() {
  local name="$1" extra="$2" label="$3"
  local bdir="$WORK/build_$name"
  local flags="$FLAGS"
  [ -n "$extra" ] && flags="$flags $extra"
  local includes="-I$TFLM -I$FLATBUFFERS/include -I$bdir/gen"

  rm -rf "$bdir"
  mkdir -p "$bdir/obj" "$bdir/gen"

  # Facts about this build, compiled into the program and printed with every run.
  cat > "$bdir/gen/tflm_ref_build_info.h" <<INFO
#define TFLM_REF_VARIANT "$label"
#define TFLM_REF_TFLM_COMMIT "$TFLM_COMMIT"
#define TFLM_REF_FLATBUFFERS "$FB_TAG (commit $FB_COMMIT)"
#define TFLM_REF_CXXFLAGS "$flags"
INFO

  echo "== tflm_ref_$name: $CXX $flags"
  local list="$bdir/compile.list"
  : > "$list"
  local src
  for src in $SOURCES; do
    [ -f "$TFLM/$src" ] || die "source not found: $TFLM/$src"
    echo "$TFLM/$src $bdir/obj/$(echo "$src" | tr '/' '_' | sed 's/\.cc$/.o/')" >> "$list"
  done
  echo "$HERE/tflm_ref.cc $bdir/obj/tflm_ref_main.o" >> "$list"

  # One compiler process per source file, $JOBS at a time. xargs stops at the first failure.
  CXX_="$CXX" FLAGS_="$flags" INCLUDES_="$includes" \
    xargs -P "$JOBS" -n 2 sh -c '"$CXX_" $FLAGS_ $INCLUDES_ -c "$0" -o "$1" || exit 255' < "$list"

  # shellcheck disable=SC2086
  "$CXX" $flags "$bdir"/obj/*.o -o "$WORK/tflm_ref_$name"
  echo "   built $WORK/tflm_ref_$name from $(wc -l < "$list" | tr -d ' ') source files"
}

mkdir -p "$WORK"
build_variant single "" "default of TensorFlow Lite Micro (TFLITE_SINGLE_ROUNDING not given to the compiler)"
build_variant double "-DTFLITE_SINGLE_ROUNDING=0" "double rounding (compiled with -DTFLITE_SINGLE_ROUNDING=0)"
