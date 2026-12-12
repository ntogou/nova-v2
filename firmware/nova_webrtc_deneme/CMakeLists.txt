# Nova V2 — WebRTC deneme programı (Aşama 2). nova_live'dan ayrı, ESP-IDF 5.5 projesi.
# Bileşenler: esp_peer (esp-webrtc-solution), esp_libsrtp ve esp_audio_codec (esp-adf-libs).
#   İnternetli bilgisayarda: main/idf_component.yml'dekiler Component Registry'den kendiliğinden iner.
#   Registry'siz derlemede: NOVA_RTC_BILESEN=<klasör> (içinde esp_peer, esp_libsrtp, esp_audio_codec, mdns) ve IDF_COMPONENT_MANAGER=0.
cmake_minimum_required(VERSION 3.16)
if(DEFINED ENV{NOVA_RTC_BILESEN})
  set(EXTRA_COMPONENT_DIRS $ENV{NOVA_RTC_BILESEN}/esp_peer $ENV{NOVA_RTC_BILESEN}/esp_libsrtp $ENV{NOVA_RTC_BILESEN}/esp_audio_codec
                           $ENV{NOVA_RTC_BILESEN}/mdns)
endif()
set(PROJECT_VER "webrtc-deneme-0.5")
include($ENV{IDF_PATH}/tools/cmake/project.cmake)
project(nova_webrtc_deneme)
