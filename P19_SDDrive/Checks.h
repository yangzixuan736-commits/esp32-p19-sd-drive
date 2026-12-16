#pragma once
#include <stdint.h>
#include <string.h>

namespace checks {
inline bool safeName(const char *s, size_t n) {
  if (!n || n > 63 || s[0] == '.' || s[n - 1] == '.') return false;
  for (size_t i = 0; i < n; ++i) {
    char c = s[i];
    if (c >= 'A' && c <= 'Z') continue;
    if (c >= 'a' && c <= 'z') continue;
    if (c >= '0' && c <= '9') continue;
    if (c == '-' || c == '_') continue;
    if (c == '.' && i > 0 && s[i - 1] != '.') continue;
    return false;
  }
  // 避免在 Windows 上无法正常保存的设备名。
  char stem[5] = {};
  size_t j = 0;
  while (j < n && s[j] != '.') {
    if (j == 4) return true;
    stem[j] = (s[j] >= 'a' && s[j] <= 'z') ? s[j] - 'a' + 'A' : s[j];
    ++j;
  }
  if (!strcmp(stem, "CON") || !strcmp(stem, "PRN") ||
      !strcmp(stem, "AUX") || !strcmp(stem, "NUL")) return false;
  if (j == 4 && stem[3] >= '1' && stem[3] <= '9' &&
      (!strncmp(stem, "COM", 3) || !strncmp(stem, "LPT", 3))) return false;
  return true;
}

inline uint32_t crcUpdate(uint32_t crc, const uint8_t *data, size_t count) {
  while (count--) {
    crc ^= *data++;
    for (int i = 0; i < 8; ++i) crc = (crc >> 1) ^ ((crc & 1U) ? 0xedb88320U : 0);
  }
  return crc;
}
}  // namespace checks
