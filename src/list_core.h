#pragma once
// Hardware-independent part of the on-device list builder, so it can be tested
// on a PC (tools/test_list_core.sh).
#include <stdint.h>
#include <string.h>

// Domain of one list line: hosts format ("0.0.0.0 domain"), plain domain or
// Adblock "||domain^". Normalised in place (lower case, no "www.", no leading
// "*." or trailing dot). Returns nullptr if the line blocks nothing.
// Mirrors the parser of tools/build_blocklist.py.
static inline const char* listLineDomain(char* line) {
  char* hash = strchr(line, '#');
  if (hash) *hash = 0;
  const char* ws = " \t\r\n";
  char* a = line + strspn(line, ws);
  if (!*a || *a == '!' || *a == '/') return nullptr;
  size_t alen = strcspn(a, ws);
  char* b = a + alen + strspn(a + alen, ws);
  size_t blen = strcspn(b, ws);
  a[alen] = 0;
  char* d;
  if (*a == '|' || *a == '@' || *a == '[') {
    // Only a whole-line "||domain^" rule can be expressed as a DNS domain.
    if (blen || alen < 4 || a[0] != '|' || a[1] != '|' || a[alen - 1] != '^') return nullptr;
    a[alen - 1] = 0;
    d = a + 2;
    if (strpbrk(d, "/*^$|")) return nullptr;
  } else if (!blen) {
    d = a;
  } else {
    // Hosts format; further host names on the line are ignored.
    if (strcmp(a, "0.0.0.0") && strcmp(a, "127.0.0.1") && strcmp(a, "::1") && strcmp(a, "::"))
      return nullptr;
    b[blen] = 0;
    d = b;
  }
  for (char* p = d; *p; p++)
    if (*p >= 'A' && *p <= 'Z') *p += 'a' - 'A';
  while (*d == '*') d++;
  while (*d == '.') d++;
  size_t n = strlen(d);
  while (n && d[n - 1] == '.') d[--n] = 0;
  if (!strncmp(d, "www.", 4)) d += 4;
  return strchr(d, '.') ? d : nullptr;
}

// Format 2 keeps only the 40-bit hash of each domain, so its Bloom filter is
// derived from that hash (splitmix64 finaliser).
static inline uint64_t bloomKey2(uint64_t h40) {
  uint64_t z = h40 + 0x9E3779B97F4A7C15ULL;
  z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ULL;
  z = (z ^ (z >> 27)) * 0x94D049BB133111EBULL;
  return z ^ (z >> 31);
}
