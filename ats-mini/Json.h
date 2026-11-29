#ifndef JSON_H
#define JSON_H

#include <stddef.h>
#include <stdint.h>

// Append src to out as the inside of a quoted JSON string: " and \ get a backslash, control
// characters become \u00XX. out is a String or anything else with += for char and const char *.
template <class S> static inline void jsonEscapeAppend(S &out, const char *src)
{
  static const char hex[] = "0123456789abcdef";
  for(; src && *src; src++) {
    uint8_t c = (uint8_t)*src;
    if(c < 0x20) {
      char u[7] = { '\\', 'u', '0', '0', hex[c >> 4], hex[c & 15], 0 };
      out += u;
    } else {
      if(c == '"' || c == '\\') out += '\\';
      out += (char)c;
    }
  }
}

// The two helpers below do not escape: both remove what would break a quoted JSON string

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
