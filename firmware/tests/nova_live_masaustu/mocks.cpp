// Ses ve ekran işlevlerinin sahteleri: link.cpp'nin kullandıkları
#include "audio.h"
#include "ui.h"
SerialMock Serial;
extern uint32_t fakeNow;
uint32_t micNextAt = 0;
int micFrames = 0;
int16_t fakeMicAmp = 300;                         // 2.9.19: testte kullanıcının sesi (yüksek = konuşuyor)
bool micReadFrame(uint8_t *out) {
  if (fakeNow < micNextAt) return false;
  micNextAt = (micNextAt ? micNextAt : fakeNow) + 80;
  int16_t *s = (int16_t *)out;                    // sabit, sıfır olmayan ses: sessizlik çerçevesinden ayırt edilsin
  for (int i = 0; i < MIC_FRAME_SAMPLES; i++) s[i] = (int16_t)(i & 1 ? fakeMicAmp : -fakeMicAmp);
  micFrames++;
  return true;
}
int micDerinAc = 0, micDerinKapa = 0;            // 2.9.37: ön kayıt kuyruğu
bool micDerin = false;
void micDerinKuyruk(bool d) { if (d) micDerinAc++; else micDerinKapa++; micDerin = d; }
size_t spkBytes = 0;
size_t spkWrite(const uint8_t *, size_t len) { spkBytes += len; return len; }
int spkFlushes = 0;
int spkSoftFlushes = 0;
int spkLastFadeMs = 0;
void spkFlush() { spkFlushes++; }
void spkSoftFlush(int fadeMs) { spkSoftFlushes++; spkLastFadeMs = fadeMs; spkFlush(); }
int spkHolds = 0, spkResumes = 0;
void spkHold(int) { spkHolds++; }
void spkResume() { spkResumes++; }
void spkMarkEnd() {}
uint32_t fakeBufferedMs = 0;                    // hoparlörde bekleyen ses (2.9.15 testi)
uint32_t spkBufferedMs() { return fakeBufferedMs; }
uint32_t echoNetSince() { return 0; }          // 2.9.19: yankı silmenin net söz anı (masaüstünde yok)
uint32_t fakeNetHeldMs = 0;
uint32_t echoNetHeldMs() { return fakeNetHeldMs; }
size_t spkFree() { return 1 << 20; }
bool fakeIsPlaying = false;
bool audioIsPlaying() { return fakeIsPlaying; }
bool fakePlayStart = false;
bool audioTakePlayStart() {
  if (!fakePlayStart) return false;
  fakePlayStart = false;
  return true;
}
bool audioTakePlayEnd() { return false; }
uint32_t fakeUnderruns = 0;
int fakePrebuf = 0;
uint32_t spkUnderrunCount() { return fakeUnderruns; }
void spkSetPrebufMs(int ms) { fakePrebuf = ms; }
void spkSetBoostDb(float) {}
uint16_t spkLevel() { return 0; }
uint32_t spkOverflowCount() { return 0; }
uint32_t fakeMicDrops = 0;
uint32_t micDropCount() { return fakeMicDrops; }
void uiSetState(UiState) {}
#include <string>
std::string ekranNova;                           // Nova'nın ekrana giden sözü (2.9.40 testi)
void uiText(const char *k, const char *t, bool) { if (!strcmp(k, "nova")) ekranNova += t; }
void uiClearText() {}
