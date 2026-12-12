# Nova (2.9.32): microWakeWord'ün ses özellikleri (TFLite Micro "microfrontend": 40 mel kanalı, 30 ms pencere,
# 10 ms adım, gürültü azaltma, PCAN). Kaynak: github.com/rhasspy/pymicro-features v2.0.2 (eğitimde kullanılan
# pymicro-features paketiyle aynı C kodu; özellikler bit bit aynı olsun diye). Yalnızca kütüphane kısmı derlenir.
set(L tensorflow/lite/experimental/microfrontend/lib)
idf_component_register(
  SRCS ${L}/kiss_fft_int16.cc ${L}/fft.cc ${L}/fft_util.cc ${L}/filterbank.cc ${L}/filterbank_util.cc
       ${L}/frontend.cc ${L}/frontend_util.cc ${L}/log_lut.cc ${L}/log_scale.cc ${L}/log_scale_util.cc
       ${L}/noise_reduction.cc ${L}/noise_reduction_util.cc ${L}/pcan_gain_control.cc
       ${L}/pcan_gain_control_util.cc ${L}/window.cc ${L}/window_util.cc
  INCLUDE_DIRS "."
  PRIV_INCLUDE_DIRS "kissfft")
target_compile_options(${COMPONENT_LIB} PRIVATE -DFIXED_POINT=16 -Wno-unused-variable -Wno-sign-compare)
