// ArduinoJson için ortak PSRAM ayırıcısı (2.9.23, inceleme A5).
// Varsayılan malloc 4 KB altı ayırmaları iç RAM'e koyar; oturum içi JSON işlemleri PSRAM'de çalışsın diye
// büyük/küçük bütün JsonDocument'lara psJsonAlloc() verilir. Masaüstü testlerinde standart malloc/free kullanır.
#pragma once
#include "psbuf.h"
#include "src/ArduinoJson-v7.4.2.h"
#include <stdlib.h>

struct PsJsonAlloc : ArduinoJson::Allocator {
  void *allocate(size_t n) override {
#ifndef NOVA_HOST_TEST
    void *p = heap_caps_malloc(n, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (p) return p;
#endif
    return malloc(n);
  }
  void deallocate(void *p) override { free(p); }
  void *reallocate(void *p, size_t n) override {
#ifndef NOVA_HOST_TEST
    void *q = heap_caps_realloc(p, n, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    return q ? q : realloc(p, n);
#else
    return realloc(p, n);
#endif
  }
};

inline ArduinoJson::Allocator *psJsonAlloc() {
  static PsJsonAlloc al;
  return &al;
}
