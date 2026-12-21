#pragma once
// Builds the block list on the device from the maintainers' text lists
// (single-app variant). Included by main.cpp.
//
// The lists are larger than the flash, so they are parsed while streaming:
//   1. every domain becomes a 40-bit hash, appended to one of 64 bucket files
//      chosen by its top bits;
//   2. each bucket is sorted and de-duplicated in RAM and appended to the output;
//   3. a Bloom filter and the header are appended.
//
// File format 2: [sorted 5-byte hashes][bloom][20-byte header, version 2]
// (the header is a trailer because the count is only known at the end).

static const int LB_BUCKETS = 64;
static const size_t LB_BUF = 1000;                 // per bucket, multiple of 5
static const uint32_t LB_BLOOM_BITS = 1UL << 20;   // 128 KB
static const char* LB_TMP = "/blocklist.new";

static String lbBucketPath(int i) { return "/b" + String(i); }

static void lbCleanup() {
  for (int i = 0; i < LB_BUCKETS; i++) LittleFS.remove(lbBucketPath(i));
  LittleFS.remove(LB_TMP);
}

// Receives the HTTP body, splits it into lines and stores the hashes.
class ListSink : public Stream {
 public:
  uint8_t* buf[LB_BUCKETS] = {};
  size_t used[LB_BUCKETS] = {};
  uint32_t domains = 0;
  bool failed = false;

  bool begin() {
    for (int i = 0; i < LB_BUCKETS; i++)
      if (!(buf[i] = (uint8_t*)malloc(LB_BUF))) return false;
    return true;
  }
  ~ListSink() override {
    for (int i = 0; i < LB_BUCKETS; i++) free(buf[i]);
  }
  size_t write(uint8_t c) override { return write(&c, 1); }
  size_t write(const uint8_t* data, size_t n) override {
    for (size_t i = 0; i < n && !failed; i++) {
      char c = (char)data[i];
      if (c == '\n') endLine();
      else if (len < sizeof(line) - 1) line[len++] = c;
      else tooLong = true;
      if (++bytes % 8192 == 0) delay(1);  // let the idle task run
    }
    return failed ? 0 : n;
  }
  void endLine() {
    line[len] = 0;
    const char* d = tooLong ? nullptr : listLineDomain(line);
    len = 0;
    tooLong = false;
    if (!d) return;
    uint64_t h = fnv40(d, strlen(d));
    int b = (int)(h >> 34);          // top 6 bits: LB_BUCKETS = 64
    packHash40(h, buf[b] + used[b]);
    used[b] += HASH_BYTES;
    domains++;
    if (used[b] == LB_BUF) flushBucket(b);
  }
  bool finish() {
    for (int i = 0; i < LB_BUCKETS && !failed; i++)
      if (used[i]) flushBucket(i);
    return !failed;
  }
  int available() override { return 0; }
  int read() override { return -1; }
  int peek() override { return -1; }
  void flush() override {}

 private:
  char line[256];
  size_t len = 0;
  uint32_t bytes = 0;
  bool tooLong = false;

  void flushBucket(int b) {
    File f = LittleFS.open(lbBucketPath(b), "a");
    if (!f || f.write(buf[b], used[b]) != used[b]) failed = true;  // flash full
    if (f) f.close();
    used[b] = 0;
  }
};

static int lbCompare(const void* x, const void* y) {  // little-endian 40-bit
  const uint8_t* a = (const uint8_t*)x;
  const uint8_t* b = (const uint8_t*)y;
  for (int k = HASH_BYTES - 1; k >= 0; k--)
    if (a[k] != b[k]) return a[k] < b[k] ? -1 : 1;
  return 0;
}

// Sorted, unique hashes of all buckets into LB_TMP. Returns their number, 0 on error.
static uint32_t lbMerge() {
  File out = LittleFS.open(LB_TMP, "w");
  if (!out) return 0;
  uint32_t total = 0;
  for (int i = 0; i < LB_BUCKETS; i++) {
    File f = LittleFS.open(lbBucketPath(i), "r");
    if (!f) continue;  // empty bucket
    size_t size = f.size();
    uint8_t* h = (uint8_t*)malloc(size);
    bool ok = h && f.read(h, size) == size;
    if (!ok) LOG("[lists] bucket %d: cannot load %u bytes (largest block %u)\n",
                 i, (unsigned)size, (unsigned)ESP.getMaxAllocHeap());
    f.close();
    LittleFS.remove(lbBucketPath(i));  // free flash before writing
    if (ok) {
      size_t n = size / HASH_BYTES, m = 0;
      qsort(h, n, HASH_BYTES, lbCompare);
      for (size_t j = 0; j < n; j++) {
        if (m && !memcmp(h + (m - 1) * HASH_BYTES, h + j * HASH_BYTES, HASH_BYTES)) continue;
        memmove(h + m * HASH_BYTES, h + j * HASH_BYTES, HASH_BYTES);
        m++;
      }
      ok = out.write(h, m * HASH_BYTES) == m * HASH_BYTES;
      if (!ok) LOG("[lists] bucket %d: write failed (FS %u/%u)\n", i,
                   (unsigned)LittleFS.usedBytes(), (unsigned)LittleFS.totalBytes());
      total += m;
    }
    free(h);
    if (!ok) { out.close(); return 0; }
    delay(1);
  }
  out.close();
  return total;
}

// Appends Bloom filter and header to the n hashes in LB_TMP. The filter is
// larger than the RAM that can be allocated here, so it is built one slice at a
// time: each pass over the hashes sets only the bits that fall in the slice.
static bool lbFinish(uint32_t n) {
  const size_t bloomBytes = LB_BLOOM_BITS / 8;
  size_t sliceBytes = 32768;
  uint8_t* slice = nullptr;
  while (sliceBytes >= 2048 && !(slice = (uint8_t*)malloc(sliceBytes))) sliceBytes /= 2;
  bool bloom = slice != nullptr;
  int k = bloom ? (int)lroundf((float)LB_BLOOM_BITS / n * 0.6931f) : 0;
  if (bloom) k = k < 1 ? 1 : (k > 30 ? 30 : k);
  if (bloom) LOG("[lists] Bloom filter in %u passes (heap %u)\n",
                 (unsigned)(bloomBytes / sliceBytes), (unsigned)ESP.getFreeHeap());
  else LOG("[lists] no RAM for the Bloom filter (heap %u)\n", (unsigned)ESP.getFreeHeap());

  bool ok = true;
  for (size_t done = 0; bloom && ok && done < bloomBytes; done += sliceBytes) {
    memset(slice, 0, sliceBytes);
    File in = LittleFS.open(LB_TMP, "r");
    uint8_t b[HASH_BYTES * 200];
    size_t left = (size_t)n * HASH_BYTES;  // the file grows behind the hashes
    while (ok && left) {
      size_t want = left < sizeof(b) ? left : sizeof(b);
      ok = in && in.read(b, want) == want;
      if (!ok) break;
      left -= want;
      for (size_t o = 0; o < want; o += HASH_BYTES) {
        uint64_t h = 0;
        for (int j = 0; j < HASH_BYTES; j++) h |= (uint64_t)b[o + j] << (8 * j);
        uint64_t key = bloomKey2(h);
        uint32_t h1 = (uint32_t)key, h2 = (uint32_t)(key >> 32);
        if (!h2) h2 = 0xFFFFFFFF;
        for (int i = 0; i < k; i++) {
          uint32_t pos = (h1 + i * h2) % LB_BLOOM_BITS;
          size_t at = (size_t)(pos >> 3) - done;  // wraps around below the slice
          if (at < sliceBytes) slice[at] |= 1 << (pos & 7);
        }
      }
      delay(1);
    }
    in.close();
    if (ok) {
      File out = LittleFS.open(LB_TMP, "a");
      ok = out && out.write(slice, sliceBytes) == sliceBytes;
      if (out) out.close();
    }
  }
  free(slice);

  uint8_t hdr[BL_HEADER_SIZE] = {'C', 'A', 'D', 'B', 2, HASH_BYTES};
  uint32_t bits = bloom ? LB_BLOOM_BITS : 0;
  for (int j = 0; j < 4; j++) { hdr[6 + j] = n >> (8 * j); hdr[10 + j] = bits >> (8 * j); }
  hdr[14] = k;
  if (ok) {
    File out = LittleFS.open(LB_TMP, "a");
    ok = out && out.write(hdr, BL_HEADER_SIZE) == BL_HEADER_SIZE;
    if (out) out.close();
  }
  return ok;
}

// One GET of a list; with sink == nullptr only checks that it is reachable.
static bool lbGet(const String& url, ListSink* sink, String& error) {
  WiFiClientSecure cs;
  cs.setInsecure();  // no CA store on the device, as for the binary download
  cs.setHandshakeTimeout(30);
  HTTPClient http;
  http.setTimeout(30000);
  http.setConnectTimeout(15000);
  http.setReuse(false);
  http.setFollowRedirects(HTTPC_FORCE_FOLLOW_REDIRECTS);
  if (!http.begin(cs, url)) { error = "bad URL " + url; return false; }
  int code = http.GET();
  bool ok = code == HTTP_CODE_OK;
  if (!ok) error = "HTTP " + String(code) + " for " + url;
  if (ok && sink) {
    int written = http.writeToStream(sink);  // fails if the body is truncated
    sink->endLine();                         // last line without newline
    ok = written > 0 && !sink->failed;
    if (!ok) error = (sink->failed ? String("flash full") : "download failed (" + String(written) + ")") + " for " + url;
  }
  http.end();
  return ok;
}

// urls: space-separated list URLs. Reboots into the new list on success. There
// is no room for the old list next to the temporary files, so it is deleted
// once all sources answer; after a later failure the loop retries.
static bool buildBlocklistFromSources(const String& urls, String& status) {
  String url[8];
  int count = 0;
  for (int from = 0; from < (int)urls.length() && count < 8;) {
    int to = urls.indexOf(' ', from);
    if (to < 0) to = urls.length();
    if (to > from) url[count++] = urls.substring(from, to);
    from = to + 1;
  }
  if (!count) { status = "no list URL"; return false; }
  // TLS needs the RAM held by the Bloom filter. Without it lookups still work
  // (every name is searched in flash).
  free(bloomFilter);
  bloomFilter = nullptr;
  for (int i = 0; i < count; i++) {
    LOG("[lists] checking %s (heap %u)\n", url[i].c_str(), (unsigned)ESP.getFreeHeap());
    if (!lbGet(url[i], nullptr, status)) {
      reopenBlocklist();  // live list untouched: reload its filter
      return false;
    }
  }

  if (blocklist) blocklist.close();
  LittleFS.remove(BLOCKLIST_PATH);
  LittleFS.remove(BLOCKLIST_SIG_PATH);
  reopenBlocklist();  // counters for "no list", frees the Bloom filter
  lbCleanup();

  bool ok;
  {
    ListSink* sink = new ListSink();
    ok = sink->begin();
    if (!ok) status = "out of memory";
    for (int i = 0; i < count && ok; i++) {
      LOG("[lists] %s (heap %u)\n", url[i].c_str(), (unsigned)ESP.getFreeHeap());
      ok = lbGet(url[i], sink, status);
    }
    if (ok && !(ok = sink->finish())) status = "flash full";
    if (ok) LOG("[lists] %lu entries read, FS %u/%u\n", (unsigned long)sink->domains,
                (unsigned)LittleFS.usedBytes(), (unsigned)LittleFS.totalBytes());
    delete sink;
  }
  uint32_t n = 0;
  if (ok && !(ok = (n = lbMerge()) > 0)) status = "merge failed";
  if (ok && !(ok = lbFinish(n))) status = "write failed";
  if (!ok) { lbCleanup(); return false; }
  LittleFS.rename(LB_TMP, BLOCKLIST_PATH);
  LOG("[lists] %lu unique domains, restarting\n", (unsigned long)n);
  delay(500);
  ESP.restart();  // loads the list with an unfragmented heap
  return true;
}
