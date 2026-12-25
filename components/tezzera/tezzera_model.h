#pragma once

#include <algorithm>
#include <cctype>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

namespace esphome::tezzera {

enum class AddressKind : uint8_t { INVALID = 0, WALLET = 1, CONTRACT = 2 };

enum class MediaKind : uint8_t {
  UNKNOWN = 0,
  STILL = 1,
  GIF = 2,
  VIDEO = 3,
  INTERACTIVE = 4,
};

enum class MediaFilter : uint8_t {
  ALL = 0,
  STILLS_AND_GIFS = 1,
  STILLS_ONLY = 2,
};

enum class SortMethod : uint8_t {
  NEWEST = 0,
  OLDEST = 1,
  RANDOM = 2,
  POPULAR = 3,
  TITLE = 4,
};

enum class Rendition : uint8_t {
  NONE = 0,
  THUMB288 = 1,
  THUMB400 = 2,
  ALEATORY_THUMB = 3,
};

enum class ClockScrim : uint8_t {
  NONE = 0,
  LIGHT = 1,
  MEDIUM = 2,
  DARK = 3,
};

struct ClockParts {
  char digits[16] = {};
  char ampm[8] = {};
};

struct ClockRowItem {
  uint32_t icon = 0;
  char text[32] = {};
  uint32_t since = 0;
};

enum class ArtworkOrigin : uint8_t {
  WALLET_FEED = 0,
  SORTED_WALLET = 1,
  CONTRACT = 2,
};

enum class AgeUnit : uint8_t {
  NOW = 0,
  MINUTES = 1,
  HOURS = 2,
  DAYS = 3,
};

struct RelativeAge {
  AgeUnit unit = AgeUnit::NOW;
  uint32_t value = 0;
};

inline constexpr size_t kMaxDeckItemsPsram = 24;
inline constexpr size_t kMaxDeckItemsLowRam = 6;
inline constexpr size_t kMaxProfileCachePsram = 32;
inline constexpr size_t kMaxProfileCacheLowRam = 8;

inline size_t max_deck_items(bool has_psram) {
  return has_psram ? kMaxDeckItemsPsram : kMaxDeckItemsLowRam;
}

inline size_t max_profile_cache(bool has_psram) {
  return has_psram ? kMaxProfileCachePsram : kMaxProfileCacheLowRam;
}

struct SortParams {
  const char *dir;
  const char *field;
};

// Fixed-size POD-friendly record safe to store inside tessera::List in PSRAM
// without heap-allocated std::string members competing for internal Wi-Fi RAM.
// MIME strings and token symbol are classified during parsing and intentionally omitted.
struct Artwork {
  char contract[40] = {};
  char contract_alias[44] = {};
  char token_id[24] = {};
  char standard[8] = {};
  char title[48] = {};
  char creator[40] = {};
  uint16_t width = 0;
  uint16_t height = 0;
  uint32_t file_size = 0;
  uint32_t timestamp = 0;
  uint32_t transfers = 0;
  MediaKind media_kind = MediaKind::UNKNOWN;
  ArtworkOrigin origin = ArtworkOrigin::WALLET_FEED;
  bool is_aleatory = false;
};

inline bool is_base58_char(char c) {
  static constexpr const char *kAlphabet =
      "123456789ABCDEFGHJKLMNPQRSTUVWXYZabcdefghijkmnopqrstuvwxyz";
  return c != '\0' && std::strchr(kAlphabet, c) != nullptr;
}

// Copy UTF-8 string into fixed buffer without splitting a multi-byte character.
inline void copy_utf8(char *dst, size_t dst_size, const char *src) {
  if (!dst || dst_size == 0) return;
  if (!src) {
    dst[0] = '\0';
    return;
  }
  const size_t len = std::strlen(src);
  size_t n = std::min(len, dst_size - 1);
  if (n < len) {
    while (n > 0 && (static_cast<unsigned char>(src[n]) & 0xC0u) == 0x80u) {
      --n;
    }
  }
  if (n > 0) std::memcpy(dst, src, n);
  dst[n] = '\0';
}

// Trim leading/trailing ASCII whitespace into a fixed buffer.
inline void copy_trimmed(char *dst, size_t dst_size, const char *src) {
  if (!dst || dst_size == 0) return;
  if (!src) {
    dst[0] = '\0';
    return;
  }
  while (*src && std::isspace(static_cast<unsigned char>(*src))) ++src;
  size_t len = std::strlen(src);
  while (len > 0 && std::isspace(static_cast<unsigned char>(src[len - 1]))) --len;
  size_t n = std::min(len, dst_size - 1);
  if (n < len) {
    while (n > 0 && (static_cast<unsigned char>(src[n]) & 0xC0u) == 0x80u) {
      --n;
    }
  }
  if (n > 0) std::memcpy(dst, src, n);
  dst[n] = '\0';
}

inline int ascii_casecmp(const char *a, const char *b) {
  if (!a) a = "";
  if (!b) b = "";
  while (*a && *b) {
    const int ca = std::tolower(static_cast<unsigned char>(*a));
    const int cb = std::tolower(static_cast<unsigned char>(*b));
    if (ca != cb) return ca - cb;
    ++a;
    ++b;
  }
  return std::tolower(static_cast<unsigned char>(*a)) -
         std::tolower(static_cast<unsigned char>(*b));
}

inline bool starts_with_ci(const char *s, const char *prefix) {
  if (!s || !prefix) return false;
  while (*prefix) {
    if (std::tolower(static_cast<unsigned char>(*s)) !=
        std::tolower(static_cast<unsigned char>(*prefix))) {
      return false;
    }
    ++s;
    ++prefix;
  }
  return true;
}

inline bool is_safe_token_id(const char *id) {
  if (!id || !id[0]) return false;
  for (size_t i = 0; id[i]; ++i) {
    if (i >= 30 || !std::isdigit(static_cast<unsigned char>(id[i]))) return false;
  }
  return true;
}

inline AddressKind classify_address(const char *raw) {
  if (!raw) return AddressKind::INVALID;
  while (*raw && std::isspace(static_cast<unsigned char>(*raw))) ++raw;
  size_t len = std::strlen(raw);
  while (len > 0 && std::isspace(static_cast<unsigned char>(raw[len - 1]))) --len;
  if (len != 36) return AddressKind::INVALID;
  for (size_t i = 0; i < len; ++i) {
    if (!is_base58_char(raw[i])) return AddressKind::INVALID;
  }
  if (raw[0] == 't' && raw[1] == 'z' &&
      (raw[2] == '1' || raw[2] == '2' || raw[2] == '3' || raw[2] == '4')) {
    return AddressKind::WALLET;
  }
  if (raw[0] == 'K' && raw[1] == 'T' && raw[2] == '1') {
    return AddressKind::CONTRACT;
  }
  return AddressKind::INVALID;
}

inline MediaKind classify_single_mime(const char *mime) {
  if (!mime || !mime[0]) return MediaKind::UNKNOWN;
  while (*mime && std::isspace(static_cast<unsigned char>(*mime))) ++mime;
  if (!mime[0]) return MediaKind::UNKNOWN;
  if (starts_with_ci(mime, "image/gif")) return MediaKind::GIF;
  if (starts_with_ci(mime, "image/")) return MediaKind::STILL;
  if (starts_with_ci(mime, "video/")) return MediaKind::VIDEO;
  if (starts_with_ci(mime, "text/html") ||
      starts_with_ci(mime, "application/x-directory") ||
      starts_with_ci(mime, "model/") ||
      starts_with_ci(mime, "application/pdf") ||
      starts_with_ci(mime, "audio/") ||
      starts_with_ci(mime, "image/svg+xml")) {
    return MediaKind::INTERACTIVE;
  }
  return MediaKind::UNKNOWN;
}

inline bool is_aleatory_symbol(const char *sym) {
  if (!sym || !sym[0]) return false;
  char trimmed[16] = {};
  copy_trimmed(trimmed, sizeof(trimmed), sym);
  return ascii_casecmp(trimmed, "ALEA") == 0;
}

inline MediaKind classify_media(const char *primary_mime, const char *secondary_mime,
                                const char *symbol = nullptr) {
  // Check SVG before generic image/ prefix since SVG is interactive/vector.
  if (primary_mime && starts_with_ci(primary_mime, "image/svg")) {
    return MediaKind::INTERACTIVE;
  }
  MediaKind primary = classify_single_mime(primary_mime);
  if (primary != MediaKind::UNKNOWN) return primary;
  if (secondary_mime && starts_with_ci(secondary_mime, "image/svg")) {
    return MediaKind::INTERACTIVE;
  }
  MediaKind secondary = classify_single_mime(secondary_mime);
  if (secondary != MediaKind::UNKNOWN) return secondary;
  // ALEATORY-001 pieces omit formats[] but pin a canonical 1000x1000 static PNG capture.
  if (is_aleatory_symbol(symbol)) return MediaKind::STILL;
  return MediaKind::UNKNOWN;
}

inline bool matches_filter(const Artwork &art, MediaFilter filter) {
  switch (filter) {
    case MediaFilter::ALL:
      return true;
    case MediaFilter::STILLS_AND_GIFS:
      return art.media_kind == MediaKind::STILL ||
             art.media_kind == MediaKind::GIF ||
             art.media_kind == MediaKind::UNKNOWN;
    case MediaFilter::STILLS_ONLY:
      return art.media_kind == MediaKind::STILL;
  }
  return true;
}

inline bool parse_dimensions(const char *dim, uint16_t &w, uint16_t &h) {
  w = 0;
  h = 0;
  if (!dim || !dim[0]) return false;
  const char *p = dim;
  while (*p && std::isspace(static_cast<unsigned char>(*p))) ++p;
  if (!std::isdigit(static_cast<unsigned char>(*p))) return false;
  unsigned long pw = 0;
  while (std::isdigit(static_cast<unsigned char>(*p))) {
    pw = pw * 10 + static_cast<unsigned long>(*p - '0');
    if (pw > 65535UL) return false;
    ++p;
  }
  while (*p && std::isspace(static_cast<unsigned char>(*p))) ++p;
  if (*p == 'x' || *p == 'X') {
    ++p;
  } else if (static_cast<unsigned char>(p[0]) == 0xC3 &&
             static_cast<unsigned char>(p[1]) == 0x97) {
    p += 2;  // UTF-8 multiplication sign
  } else {
    return false;
  }
  while (*p && std::isspace(static_cast<unsigned char>(*p))) ++p;
  if (!std::isdigit(static_cast<unsigned char>(*p))) return false;
  unsigned long ph = 0;
  while (std::isdigit(static_cast<unsigned char>(*p))) {
    ph = ph * 10 + static_cast<unsigned long>(*p - '0');
    if (ph > 65535UL) return false;
    ++p;
  }
  while (*p && std::isspace(static_cast<unsigned char>(*p))) ++p;
  if (*p != '\0' || pw == 0 || ph == 0) return false;
  w = static_cast<uint16_t>(pw);
  h = static_cast<uint16_t>(ph);
  return true;
}

inline uint32_t parse_u32(const char *s) {
  if (!s || !s[0]) return 0;
  while (*s && std::isspace(static_cast<unsigned char>(*s))) ++s;
  if (!std::isdigit(static_cast<unsigned char>(*s))) return 0;
  char *end = nullptr;
  unsigned long v = std::strtoul(s, &end, 10);
  if (end == s) return 0;
  return v > 0xFFFFFFFFUL ? 0xFFFFFFFFU : static_cast<uint32_t>(v);
}

// Select the smallest sufficient HTTP 200 (no-redirect) CDN rendition for the
// target pixel dimensions and source TZIP-21 natural dimensions.
// Aleatory tokens try aleatory.art/api/thumb first, then fall back to Objkt CDN.
inline Rendition pick_rendition(const Artwork &art, int target_w, int target_h, uint8_t attempt = 0) {
  if (classify_address(art.contract) != AddressKind::CONTRACT || !is_safe_token_id(art.token_id)) {
    return Rendition::NONE;
  }
  const int target_max = std::max(target_w, target_h);
  const int src_max = std::max<int>(art.width, art.height);
  const bool prefer_288 = (target_max > 0 && target_max <= 288) || (src_max > 0 && src_max <= 288);
  const Rendition primary = prefer_288 ? Rendition::THUMB288 : Rendition::THUMB400;
  const Rendition secondary =
      primary == Rendition::THUMB288 ? Rendition::THUMB400 : Rendition::THUMB288;
  if (art.is_aleatory) {
    if (attempt == 0) return Rendition::ALEATORY_THUMB;
    if (attempt == 1) return primary;
    if (attempt == 2) return secondary;
    return Rendition::NONE;
  }
  if (attempt == 0) return primary;
  if (attempt == 1) return secondary;
  return Rendition::NONE;
}

inline std::string build_media_url(const Artwork &art, Rendition r) {
  if (r == Rendition::NONE) return {};
  if (classify_address(art.contract) != AddressKind::CONTRACT || !is_safe_token_id(art.token_id)) {
    return {};
  }
  if (r == Rendition::ALEATORY_THUMB) {
    std::string url;
    url.reserve(112);
    url += "https://aleatory.art/api/thumb/";
    url += art.contract;
    url += '/';
    url += art.token_id;
    return url;
  }
  const char *variant = r == Rendition::THUMB288 ? "thumb288" : "thumb400";
  std::string url;
  url.reserve(128);
  url += "https://assets.objkt.media/file/assets-003/";
  url += art.contract;
  url += '/';
  url += art.token_id;
  url += '/';
  url += variant;
  return url;
}

inline SortMethod parse_sort(const char *s) {
  if (!s) return SortMethod::NEWEST;
  if (ascii_casecmp(s, "oldest") == 0) return SortMethod::OLDEST;
  if (ascii_casecmp(s, "random") == 0) return SortMethod::RANDOM;
  if (ascii_casecmp(s, "popular") == 0) return SortMethod::POPULAR;
  if (ascii_casecmp(s, "title") == 0) return SortMethod::TITLE;
  return SortMethod::NEWEST;
}

inline MediaFilter parse_media_filter(const char *s) {
  if (!s) return MediaFilter::ALL;
  if (ascii_casecmp(s, "stills_gifs") == 0) return MediaFilter::STILLS_AND_GIFS;
  if (ascii_casecmp(s, "stills_only") == 0) return MediaFilter::STILLS_ONLY;
  return MediaFilter::ALL;
}

inline SortParams tzkt_sort_params(SortMethod method) {
  switch (method) {
    case SortMethod::OLDEST:
      return {"asc", "firstTime"};
    case SortMethod::POPULAR:
      return {"desc", "transfersCount"};
    case SortMethod::NEWEST:
    case SortMethod::RANDOM:
    case SortMethod::TITLE:
      return {"desc", "firstTime"};
  }
  return {"desc", "firstTime"};
}

inline SortParams tzkt_wallet_sort_params(SortMethod method) {
  switch (method) {
    case SortMethod::OLDEST:
      return {"asc", "lastTime"};
    case SortMethod::POPULAR:
      return {"desc", "transfersCount"};
    case SortMethod::NEWEST:
    case SortMethod::RANDOM:
    case SortMethod::TITLE:
      return {"desc", "lastTime"};
  }
  return {"desc", "lastTime"};
}

inline ClockScrim parse_clock_scrim(const char *s) {
  if (!s) return ClockScrim::MEDIUM;
  if (ascii_casecmp(s, "none") == 0) return ClockScrim::NONE;
  if (ascii_casecmp(s, "light") == 0) return ClockScrim::LIGHT;
  if (ascii_casecmp(s, "dark") == 0) return ClockScrim::DARK;
  return ClockScrim::MEDIUM;
}

inline uint8_t clock_scrim_opacity(ClockScrim scrim, bool night) {
  switch (scrim) {
    case ClockScrim::NONE:
      return 0;
    case ClockScrim::LIGHT:
      return night ? 110 : 85;
    case ClockScrim::MEDIUM:
      return night ? 155 : 130;
    case ClockScrim::DARK:
      return night ? 200 : 180;
  }
  return night ? 155 : 130;
}

inline ClockParts split_clock_text(const char *clock_text, int second, bool show_seconds) {
  ClockParts out;
  if (!clock_text || !clock_text[0]) return out;
  while (*clock_text && std::isspace(static_cast<unsigned char>(*clock_text))) ++clock_text;
  if (!*clock_text) return out;

  const char *sp = std::strchr(clock_text, ' ');
  char time_buf[16] = {};
  if (sp) {
    size_t len = static_cast<size_t>(sp - clock_text);
    if (len >= sizeof(time_buf)) len = sizeof(time_buf) - 1;
    std::memcpy(time_buf, clock_text, len);
    time_buf[len] = '\0';
    copy_trimmed(out.ampm, sizeof(out.ampm), sp + 1);
  } else {
    copy_trimmed(time_buf, sizeof(time_buf), clock_text);
  }

  if (show_seconds && time_buf[0]) {
    const unsigned sec = static_cast<unsigned>(std::max(0, std::min(59, second)));
    const size_t n = std::min(std::strlen(time_buf), sizeof(out.digits) - 4);
    std::memcpy(out.digits, time_buf, n);
    out.digits[n] = ':';
    out.digits[n + 1] = static_cast<char>('0' + (sec / 10U));
    out.digits[n + 2] = static_cast<char>('0' + (sec % 10U));
    out.digits[n + 3] = '\0';
  } else {
    copy_utf8(out.digits, sizeof(out.digits), time_buf);
  }
  return out;
}

inline RelativeAge compute_relative_age(uint32_t now_epoch, uint32_t since_epoch) {
  if (since_epoch == 0 || now_epoch <= since_epoch) return {AgeUnit::NOW, 0};
  const uint32_t diff = now_epoch - since_epoch;
  if (diff < 60U) return {AgeUnit::NOW, 0};
  if (diff < 3600U) return {AgeUnit::MINUTES, diff / 60U};
  if (diff < 86400U) return {AgeUnit::HOURS, diff / 3600U};
  return {AgeUnit::DAYS, diff / 86400U};
}

inline bool request_timed_out(uint32_t sent_ms, uint32_t now_ms, uint32_t timeout_ms) {
  return sent_ms != 0 && static_cast<uint32_t>(now_ms - sent_ms) >= timeout_ms;
}

inline const char *status_message_key(bool has_valid_sources, bool saw_invalid, const char *wait,
                                      bool received_response, bool has_any_data,
                                      size_t filtered_count, bool img_failed) {
  if (!has_valid_sources) {
    return saw_invalid ? "invalid_source" : "empty_setup";
  }
  const bool wait_empty = (!wait || !wait[0]);
  if (!has_any_data) {
    if (!wait_empty && std::strcmp(wait, "failed") == 0) return "failed";
    if (!wait_empty && (std::strcmp(wait, "not_filled") == 0 || std::strcmp(wait, "asking") == 0)) {
      return "loading";
    }
    if (received_response) return "empty_collection";
    if (wait_empty) return "loading";
    return "failed";
  }
  if (filtered_count == 0) return "no_matches";
  if (img_failed) return "image_unavailable";
  return "";
}

inline uint32_t xorshift32(uint32_t &state) {
  if (state == 0) state = 0x9E3779B9U;
  uint32_t x = state;
  x ^= x << 13;
  x ^= x >> 17;
  x ^= x << 5;
  state = x;
  return x;
}

inline bool artwork_tie_less(const Artwork &a, const Artwork &b) {
  const int cc = std::strcmp(a.contract, b.contract);
  if (cc != 0) return cc < 0;
  return std::strcmp(a.token_id, b.token_id) < 0;
}

inline void sort_artworks(Artwork *items, size_t count, SortMethod method, uint32_t &rng_state) {
  if (!items || count < 2) return;
  if (method == SortMethod::RANDOM) {
    // Canonical order first so shuffles are reproducible for a given seed.
    std::sort(items, items + count, artwork_tie_less);
    for (size_t i = count - 1; i > 0; --i) {
      const size_t j = xorshift32(rng_state) % (i + 1);
      if (i != j) std::swap(items[i], items[j]);
    }
    return;
  }
  std::sort(items, items + count, [method](const Artwork &a, const Artwork &b) {
    switch (method) {
      case SortMethod::NEWEST:
        if (a.timestamp != b.timestamp) return a.timestamp > b.timestamp;
        break;
      case SortMethod::OLDEST:
        if (a.timestamp != b.timestamp) return a.timestamp < b.timestamp;
        break;
      case SortMethod::POPULAR:
        if (a.transfers != b.transfers) return a.transfers > b.transfers;
        if (a.timestamp != b.timestamp) return a.timestamp > b.timestamp;
        break;
      case SortMethod::TITLE: {
        const char *ta = a.title[0] ? a.title : a.token_id;
        const char *tb = b.title[0] ? b.title : b.token_id;
        const int cmp = ascii_casecmp(ta, tb);
        if (cmp != 0) return cmp < 0;
        break;
      }
      case SortMethod::RANDOM:
        break;
    }
    return artwork_tie_less(a, b);
  });
}

inline bool dedup_contains(const Artwork *items, size_t count, const char *contract, const char *token_id) {
  if (!items || !contract || !token_id) return false;
  for (size_t i = 0; i < count; ++i) {
    if (std::strcmp(items[i].contract, contract) == 0 &&
        std::strcmp(items[i].token_id, token_id) == 0) {
      return true;
    }
  }
  return false;
}

inline bool dedup_append(Artwork *items, size_t &count, size_t capacity, const Artwork &item) {
  if (!items || count >= capacity) return false;
  if (!item.contract[0] || !item.token_id[0]) return false;
  if (dedup_contains(items, count, item.contract, item.token_id)) return false;
  items[count++] = item;
  return true;
}

inline std::string short_address(const char *addr) {
  if (!addr || !addr[0]) return {};
  const size_t len = std::strlen(addr);
  if (len <= 11) return std::string(addr);
  std::string out;
  out.reserve(11);
  out.append(addr, 4);
  out += "...";
  out.append(addr + len - 4, 4);
  return out;
}

inline std::string format_file_size(uint32_t bytes) {
  if (bytes == 0) return {};
  char buf[24];
  if (bytes < 1024U) {
    std::snprintf(buf, sizeof(buf), "%u B", static_cast<unsigned>(bytes));
  } else if (bytes < 1024U * 1024U) {
    std::snprintf(buf, sizeof(buf), "%u KB", static_cast<unsigned>((bytes + 512U) / 1024U));
  } else {
    const float mb = static_cast<float>(bytes) / (1024.0f * 1024.0f);
    std::snprintf(buf, sizeof(buf), "%.1f MB", static_cast<double>(mb));
  }
  return std::string(buf);
}

inline std::string format_dimensions(uint16_t w, uint16_t h) {
  if (w == 0 || h == 0) return {};
  char buf[24];
  std::snprintf(buf, sizeof(buf), "%ux%u", static_cast<unsigned>(w), static_cast<unsigned>(h));
  return std::string(buf);
}

inline const char *standard_label(const char *std) {
  if (!std || !std[0]) return "";
  if (ascii_casecmp(std, "fa2") == 0) return "FA2";
  if (ascii_casecmp(std, "fa1.2") == 0 || ascii_casecmp(std, "fa12") == 0) return "FA1.2";
  return "";
}

inline const char *media_badge_key(MediaKind kind) {
  switch (kind) {
    case MediaKind::STILL:
      return "media_still";
    case MediaKind::GIF:
      return "media_gif";
    case MediaKind::VIDEO:
      return "media_video";
    case MediaKind::INTERACTIVE:
      return "media_interactive";
    case MediaKind::UNKNOWN:
      return "media_artwork";
  }
  return "media_artwork";
}

inline const char *media_badge_key(const Artwork &art) {
  if (art.is_aleatory) return "media_aleatory";
  return media_badge_key(art.media_kind);
}

inline const char *artwork_display_artist(const Artwork &art) {
  return art.creator;
}

// Derive generator collection name from Aleatory's "[Collection] #[n]" title format.
inline std::string extract_aleatory_collection(const char *title, const char *fallback = "") {
  if (title && title[0]) {
    const char *p = title;
    while ((p = std::strstr(p, " #")) != nullptr) {
      if (std::isdigit(static_cast<unsigned char>(p[2]))) {
        size_t len = static_cast<size_t>(p - title);
        while (len > 0 && std::isspace(static_cast<unsigned char>(title[len - 1]))) --len;
        if (len > 0) return std::string(title, len);
      }
      p += 2;
    }
  }
  return fallback ? std::string(fallback) : std::string();
}

inline std::string artwork_collection_text(const Artwork &art, const char *aleatory_fallback = "") {
  if (art.contract_alias[0]) return std::string(art.contract_alias);
  if (art.is_aleatory) return extract_aleatory_collection(art.title, aleatory_fallback);
  return short_address(art.contract);
}

// Fixed-size wallet identity cache record (modeled on hack.tez resolution order:
// TED reverse record / hack.tez primary domain -> TzKT ecosystem alias -> truncated address).
struct WalletProfile {
  char address[40] = {};
  char primary_domain[48] = {};
  char hack_domain[48] = {};
  char tzkt_alias[48] = {};
  bool domain_pending = false;
  bool domain_done = false;
  bool alias_pending = false;
  bool alias_done = false;
  uint32_t updated_ms = 0;
};

// Trim whitespace, strip ASCII control characters, copy UTF-8 safely, and reject
// empty/null/undefined values, the wallet address itself, or any raw Tezos address.
inline bool normalize_profile_name(char *dst, size_t dst_size, const char *raw,
                                   const char *wallet_address) {
  if (!dst || dst_size == 0) return false;
  dst[0] = '\0';
  if (!raw || !raw[0]) return false;

  // Build cleaned text into dst while stripping ASCII control chars (< 0x20 or 0x7F).
  size_t out = 0;
  const unsigned char *p = reinterpret_cast<const unsigned char *>(raw);
  while (*p && out < dst_size - 1) {
    const unsigned char c = *p++;
    if (c < 0x20u || c == 0x7Fu) continue;
    if (out == 0 && std::isspace(c)) continue;
    dst[out++] = static_cast<char>(c);
  }
  while (out > 0 && std::isspace(static_cast<unsigned char>(dst[out - 1]))) {
    --out;
  }
  // If we stopped mid-input, ensure we did not split a multi-byte UTF-8 sequence.
  if (*p != '\0') {
    while (out > 0 && (static_cast<unsigned char>(dst[out - 1]) & 0xC0u) == 0x80u) {
      --out;
    }
    if (out > 0 && (static_cast<unsigned char>(dst[out - 1]) & 0xC0u) == 0xC0u) {
      --out;
    }
    while (out > 0 && std::isspace(static_cast<unsigned char>(dst[out - 1]))) {
      --out;
    }
  }
  dst[out] = '\0';

  if (out == 0) return false;
  if (ascii_casecmp(dst, "null") == 0 || ascii_casecmp(dst, "undefined") == 0) {
    dst[0] = '\0';
    return false;
  }
  if (wallet_address && wallet_address[0] && ascii_casecmp(dst, wallet_address) == 0) {
    dst[0] = '\0';
    return false;
  }
  if (classify_address(dst) != AddressKind::INVALID) {
    dst[0] = '\0';
    return false;
  }
  return true;
}

inline std::string resolve_profile_display_name(const WalletProfile &profile) {
  char buf[48] = {};
  if (normalize_profile_name(buf, sizeof(buf), profile.primary_domain, profile.address)) {
    return std::string(buf);
  }
  if (normalize_profile_name(buf, sizeof(buf), profile.hack_domain, profile.address)) {
    return std::string(buf);
  }
  if (normalize_profile_name(buf, sizeof(buf), profile.tzkt_alias, profile.address)) {
    return std::string(buf);
  }
  return {};
}

inline std::string format_artist_name(const Artwork &art, const WalletProfile *profile,
                                      const char *unknown_label) {
  if (!art.creator[0]) {
    return unknown_label ? std::string(unknown_label) : std::string();
  }
  if (classify_address(art.creator) != AddressKind::WALLET) {
    char clean[48] = {};
    copy_trimmed(clean, sizeof(clean), art.creator);
    return clean[0] ? std::string(clean)
                    : (unknown_label ? std::string(unknown_label) : std::string());
  }
  if (profile != nullptr && std::strcmp(profile->address, art.creator) == 0) {
    std::string best = resolve_profile_display_name(*profile);
    if (!best.empty()) return best;
  }
  return short_address(art.creator);
}

inline bool profile_needs_alias_fallback(const WalletProfile &profile) {
  return profile.domain_done && !profile.alias_done && !profile.alias_pending &&
         resolve_profile_display_name(profile).empty();
}

inline bool profile_is_stale(const WalletProfile &profile, uint32_t now_ms, uint32_t ttl_ms) {
  return profile.updated_ms != 0 && static_cast<uint32_t>(now_ms - profile.updated_ms) >= ttl_ms;
}

}  // namespace esphome::tezzera
