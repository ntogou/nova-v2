#!/bin/bash
# Masaüstü için TFLite Micro (esp-tflite-micro 1.4.1'in kaynakları, ESP-NN'siz başvuru çekirdekleri) ve ses özellikleri
# (pymicro-features 2.0.2) kütüphanesi: özel uyandırma motoru testi (t_mww) bunlara bağlanır. Bir kez derlenir.
# Kullanım: tflm_derle.sh <esp-tflite-micro klasörü> <mikro_ozellik klasörü> <çıktı klasörü>
set -e
T=${1:?esp-tflite-micro}; F=${2:?mikro_ozellik}; O=${3:?cikti}
mkdir -p "$O/obj"
[ -f "$O/libtflm.a" ] && { echo "$O/libtflm.a hazır"; exit 0; }
L=$T/tensorflow/lite
src=()
for f in debug_log flatbuffer_utils memory_helpers micro_allocation_info micro_allocator micro_context \
         micro_interpreter_context micro_interpreter_graph micro_interpreter micro_log micro_op_resolver micro_profiler \
         micro_resource_variable micro_time micro_utils recording_micro_allocator system_setup; do
  src+=("$L/micro/$f.cc")
done
for f in "$L"/micro/kernels/*.cc; do
  case "$(basename "$f")" in *_test.cc|kernel_runner.cc|ethosu.cc) continue;; esac
  src+=("$f")
done
src+=("$L"/micro/tflite_bridge/*.cc "$L"/micro/memory_planner/greedy_memory_planner.cc
      "$L"/micro/memory_planner/linear_memory_planner.cc "$L"/micro/arena_allocator/*.cc
      "$L"/kernels/kernel_util.cc "$L"/core/c/common.cc "$L"/core/api/flatbuffer_conversions.cc
      "$L"/core/api/tensor_utils.cc "$L"/kernels/internal/common.cc "$L"/kernels/internal/quantization_util.cc
      "$L"/kernels/internal/portable_tensor_utils.cc "$L"/kernels/internal/tensor_utils.cc
      "$L"/kernels/internal/tensor_ctypes.cc "$L"/kernels/internal/reference/portable_tensor_utils.cc
      "$T"/tensorflow/compiler/mlir/lite/core/api/error_reporter.cc "$T"/tensorflow/compiler/mlir/lite/schema/schema_utils.cc)
FL="-std=gnu++17 -O2 -fno-exceptions -fno-rtti -fno-threadsafe-statics -DTF_LITE_STATIC_MEMORY -DTF_LITE_DISABLE_X86_NEON -DFLATBUFFERS_LOCALE_INDEPENDENT=0 -w"
INC="-I$T -I$T/third_party/flatbuffers/include -I$T/third_party/kissfft -I$T/third_party/gemmlowp -I$T/third_party/ruy"
i=0
for f in "${src[@]}"; do
  [ -f "$f" ] || continue
  i=$((i+1)); echo "$f" > /dev/null
  g++ $FL $INC -c "$f" -o "$O/obj/t$i.o" &
  (( i % 2 == 0 )) && wait
done
wait
# Ses özellikleri (eğitimdeki pymicro-features ile aynı C kodu)
FD=$F/tensorflow/lite/experimental/microfrontend/lib
for f in kiss_fft_int16 fft fft_util filterbank filterbank_util frontend frontend_util log_lut log_scale log_scale_util \
         noise_reduction noise_reduction_util pcan_gain_control pcan_gain_control_util window window_util; do
  g++ -std=gnu++17 -O2 -DFIXED_POINT=16 -w -I"$F" -I"$F/kissfft" -c "$FD/$f.cc" -o "$O/obj/f_$f.o"
done
ar rcs "$O/libtflm.a" "$O"/obj/*.o
echo "$O/libtflm.a: $(ls "$O"/obj/*.o | wc -l) nesne"
