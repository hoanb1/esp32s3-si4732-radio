#ifndef JSON_H
#define JSON_H

#include <stddef.h>
#include <stdint.h>

// Neither helper escapes: both remove what would break a quoted JSON string

// In place: such characters become spaces (the length is kept)
static inline void jsonBlank(char *s)
{
  for(; *s; s++) if(*s == '"' || *s == '\\' || (uint8_t)*s < 0x20) *s = ' ';
}

// Copy: such characters are left out; src may be null, dst is always terminated
static inline void jsonCopyClean(char *dst, const char *src, size_t maxLen)
{
  size_t j = 0;
  if(src) {
    for(size_t i = 0; src[i] != '\0' && j + 1 < maxLen; i++) {
      char c = src[i];
      if(c >= 32 && c != '"' && c != '\\') dst[j++] = c;
    }
  }
  dst[j] = '\0';
}

#endif // JSON_H
