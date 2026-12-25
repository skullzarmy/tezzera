#include <cassert>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "../components/tezzera/tezzera_model.h"

using namespace esphome::tezzera;

static Artwork make_art(const char *contract, const char *token_id, const char *title,
                        const char *std_name, const char *mime0, const char *mime1,
                        uint16_t w, uint16_t h, uint32_t size, uint32_t ts, uint32_t tx) {
  Artwork a;
  copy_utf8(a.contract, sizeof(a.contract), contract);
  copy_utf8(a.token_id, sizeof(a.token_id), token_id);
  copy_utf8(a.title, sizeof(a.title), title);
  copy_utf8(a.standard, sizeof(a.standard), std_name);
  a.width = w;
  a.height = h;
  a.file_size = size;
  a.timestamp = ts;
  a.transfers = tx;
  a.media_kind = classify_media(mime0, mime1);
  return a;
}

static void test_classify_address() {
  assert(classify_address("tz1burnburnburnburnburnburnburjAYjjX") == AddressKind::WALLET);
  assert(classify_address("tz1Wn4Wc6d6jieFpj2DJaNEC7HXcwKexW2By") == AddressKind::WALLET);
  assert(classify_address("  tz2FktQq7TMVioRJHqDBAx1WmEnCpRcUnv7Y  ") == AddressKind::WALLET);
  assert(classify_address("tz3WXYtyDUNL91qfiCJtVUX746QpNv5i5ve5") == AddressKind::WALLET);
  assert(classify_address("tz4F2fxvNoX5D2q7X5o3x5h5x5x5x5x5x5x5") == AddressKind::WALLET);
  assert(classify_address("KT1RJ6PbjHpwc3M5rw5s2Nbmefwbuwbdxton") == AddressKind::CONTRACT);
  assert(classify_address("KT1XaCf6gkjFnKg3QmPfn6gep53moMvjkj1E") == AddressKind::CONTRACT);

  // Invalid inputs: wrong prefix, wrong length, non-base58 chars (0, O, I, l), empty
  assert(classify_address(nullptr) == AddressKind::INVALID);
  assert(classify_address("") == AddressKind::INVALID);
  assert(classify_address("tz1short") == AddressKind::INVALID);
  assert(classify_address("tz5burnburnburnburnburnburnburjAYjjX") == AddressKind::INVALID);
  assert(classify_address("KT2RJ6PbjHpwc3M5rw5s2Nbmefwbuwbdxton") == AddressKind::INVALID);
  assert(classify_address("0x1234567890abcdef1234567890abcdef12") == AddressKind::INVALID);
  assert(classify_address("KT1RJ6PbjHpwc3M5rw5s2Nbmefwbuwbdxto0") == AddressKind::INVALID);
  assert(classify_address("KT1RJ6PbjHpwc3M5rw5s2NbmefwbuwbdxtoO") == AddressKind::INVALID);
  assert(classify_address("KT1RJ6PbjHpwc3M5rw5s2NbmefwbuwbdxtoI") == AddressKind::INVALID);
  assert(classify_address("KT1RJ6PbjHpwc3M5rw5s2Nbmefwbuwbdxtol") == AddressKind::INVALID);
  assert(classify_address("KT1RJ6PbjHpwc3M5rw5s2Nbmefwbuwbdxton1") == AddressKind::INVALID);
}

static void test_media_and_filters() {
  assert(classify_media("image/jpeg", "") == MediaKind::STILL);
  assert(classify_media("IMAGE/PNG", "") == MediaKind::STILL);
  assert(classify_media("image/webp", "") == MediaKind::STILL);
  assert(classify_media("image/gif", "") == MediaKind::GIF);
  assert(classify_media("video/mp4", "image/jpeg") == MediaKind::VIDEO);
  assert(classify_media("video/webm", "") == MediaKind::VIDEO);
  assert(classify_media("application/x-directory", "image/png") == MediaKind::INTERACTIVE);
  assert(classify_media("text/html", "image/png") == MediaKind::INTERACTIVE);
  assert(classify_media("model/gltf-binary", "") == MediaKind::INTERACTIVE);
  assert(classify_media("image/svg+xml", "") == MediaKind::INTERACTIVE);
  assert(classify_media("", "image/gif") == MediaKind::GIF);
  assert(classify_media("", "") == MediaKind::UNKNOWN);

  const Artwork still = make_art("KT1RJ6PbjHpwc3M5rw5s2Nbmefwbuwbdxton", "1", "A", "fa2", "image/jpeg", "", 800, 800, 1000, 10, 1);
  const Artwork gif = make_art("KT1RJ6PbjHpwc3M5rw5s2Nbmefwbuwbdxton", "2", "B", "fa2", "image/gif", "", 800, 800, 1000, 10, 1);
  const Artwork video = make_art("KT1RJ6PbjHpwc3M5rw5s2Nbmefwbuwbdxton", "3", "C", "fa2", "video/mp4", "image/jpeg", 800, 800, 1000, 10, 1);
  const Artwork html = make_art("KT1RJ6PbjHpwc3M5rw5s2Nbmefwbuwbdxton", "4", "D", "fa2", "application/x-directory", "image/png", 800, 800, 1000, 10, 1);
  const Artwork unk = make_art("KT1RJ6PbjHpwc3M5rw5s2Nbmefwbuwbdxton", "5", "E", "fa2", "", "", 0, 0, 0, 10, 1);

  assert(matches_filter(still, MediaFilter::ALL));
  assert(matches_filter(gif, MediaFilter::ALL));
  assert(matches_filter(video, MediaFilter::ALL));
  assert(matches_filter(html, MediaFilter::ALL));
  assert(matches_filter(unk, MediaFilter::ALL));

  assert(matches_filter(still, MediaFilter::STILLS_AND_GIFS));
  assert(matches_filter(gif, MediaFilter::STILLS_AND_GIFS));
  assert(!matches_filter(video, MediaFilter::STILLS_AND_GIFS));
  assert(!matches_filter(html, MediaFilter::STILLS_AND_GIFS));
  assert(matches_filter(unk, MediaFilter::STILLS_AND_GIFS));

  assert(matches_filter(still, MediaFilter::STILLS_ONLY));
  assert(!matches_filter(gif, MediaFilter::STILLS_ONLY));
  assert(!matches_filter(video, MediaFilter::STILLS_ONLY));
  assert(!matches_filter(html, MediaFilter::STILLS_ONLY));
  assert(!matches_filter(unk, MediaFilter::STILLS_ONLY));
}

static void test_dimensions_and_rendition() {
  uint16_t w = 0, h = 0;
  assert(parse_dimensions("1024x768", w, h) && w == 1024 && h == 768);
  assert(parse_dimensions(" 233 X 350 ", w, h) && w == 233 && h == 350);
  assert(parse_dimensions("640\xc3\x97" "480", w, h) && w == 640 && h == 480);
  assert(!parse_dimensions("0x480", w, h));
  assert(!parse_dimensions("480x0", w, h));
  assert(!parse_dimensions("70000x100", w, h));
  assert(!parse_dimensions("bad", w, h));
  assert(!parse_dimensions("100x200px", w, h));
  assert(!parse_dimensions("", w, h));

  const Artwork hi = make_art("KT1RJ6PbjHpwc3M5rw5s2Nbmefwbuwbdxton", "887886", "Hi", "fa2", "image/jpeg", "", 768, 1152, 348194, 100, 1);
  const Artwork lo = make_art("KT1RJ6PbjHpwc3M5rw5s2Nbmefwbuwbdxton", "887887", "Lo", "fa2", "image/gif", "", 200, 200, 12000, 100, 1);
  const Artwork bad = make_art("not_a_contract", "1", "Bad", "fa2", "image/jpeg", "", 500, 500, 100, 1, 1);
  const Artwork bad_id = make_art("KT1RJ6PbjHpwc3M5rw5s2Nbmefwbuwbdxton", "12abc", "Bad", "fa2", "image/jpeg", "", 500, 500, 100, 1, 1);

  assert(pick_rendition(hi, 180, 180, 0) == Rendition::THUMB288);
  assert(pick_rendition(hi, 180, 180, 1) == Rendition::THUMB400);
  assert(pick_rendition(hi, 180, 180, 2) == Rendition::NONE);

  assert(pick_rendition(hi, 600, 400, 0) == Rendition::THUMB400);
  assert(pick_rendition(hi, 600, 400, 1) == Rendition::THUMB288);
  assert(pick_rendition(hi, 600, 400, 2) == Rendition::NONE);

  // Small natural source dimensions always prefer thumb288 even on big screens
  assert(pick_rendition(lo, 1200, 800, 0) == Rendition::THUMB288);
  assert(pick_rendition(lo, 1200, 800, 1) == Rendition::THUMB400);

  assert(pick_rendition(bad, 400, 400, 0) == Rendition::NONE);
  assert(pick_rendition(bad_id, 400, 400, 0) == Rendition::NONE);

  assert(build_media_url(hi, Rendition::THUMB288) ==
         "https://assets.objkt.media/file/assets-003/KT1RJ6PbjHpwc3M5rw5s2Nbmefwbuwbdxton/887886/thumb288");
  assert(build_media_url(hi, Rendition::THUMB400) ==
         "https://assets.objkt.media/file/assets-003/KT1RJ6PbjHpwc3M5rw5s2Nbmefwbuwbdxton/887886/thumb400");
  assert(build_media_url(hi, Rendition::NONE).empty());
}

static void test_sort_and_dedup() {
  Artwork buf[8];
  size_t count = 0;

  const Artwork a1 = make_art("KT1RJ6PbjHpwc3M5rw5s2Nbmefwbuwbdxton", "10", "Zebra", "fa2", "image/jpeg", "", 500, 500, 100, 100, 5);
  const Artwork a2 = make_art("KT1RJ6PbjHpwc3M5rw5s2Nbmefwbuwbdxton", "20", "alpha", "fa2", "image/png", "", 500, 500, 100, 300, 2);
  const Artwork a3 = make_art("KT1RJ6PbjHpwc3M5rw5s2Nbmefwbuwbdxton", "30", "Middle", "fa2", "image/gif", "", 500, 500, 100, 200, 50);
  const Artwork a4 = make_art("KT1XaCf6gkjFnKg3QmPfn6gep53moMvjkj1E", "1", "Beta", "fa2", "image/webp", "", 500, 500, 100, 400, 20);

  assert(dedup_append(buf, count, 8, a1));
  assert(!dedup_append(buf, count, 8, a1));  // duplicate ignored
  assert(dedup_append(buf, count, 8, a2));
  assert(dedup_append(buf, count, 8, a3));
  assert(dedup_append(buf, count, 8, a4));
  assert(count == 4);

  uint32_t rng = 12345u;
  sort_artworks(buf, count, SortMethod::NEWEST, rng);
  assert(std::strcmp(buf[0].token_id, "1") == 0);
  assert(std::strcmp(buf[3].token_id, "10") == 0);

  sort_artworks(buf, count, SortMethod::OLDEST, rng);
  assert(std::strcmp(buf[0].token_id, "10") == 0);
  assert(std::strcmp(buf[3].token_id, "1") == 0);

  sort_artworks(buf, count, SortMethod::POPULAR, rng);
  assert(std::strcmp(buf[0].token_id, "30") == 0);
  assert(std::strcmp(buf[1].token_id, "1") == 0);
  assert(std::strcmp(buf[3].token_id, "20") == 0);

  sort_artworks(buf, count, SortMethod::TITLE, rng);
  assert(std::strcmp(buf[0].title, "alpha") == 0);
  assert(std::strcmp(buf[1].title, "Beta") == 0);
  assert(std::strcmp(buf[2].title, "Middle") == 0);
  assert(std::strcmp(buf[3].title, "Zebra") == 0);

  // Deterministic Fisher-Yates shuffle for a given seed
  Artwork copy1[4], copy2[4];
  std::memcpy(copy1, buf, sizeof(copy1));
  std::memcpy(copy2, buf, sizeof(copy2));
  uint32_t s1 = 42u, s2 = 42u;
  sort_artworks(copy1, 4, SortMethod::RANDOM, s1);
  sort_artworks(copy2, 4, SortMethod::RANDOM, s2);
  for (size_t i = 0; i < 4; ++i) {
    assert(std::strcmp(copy1[i].token_id, copy2[i].token_id) == 0);
  }
  assert(s1 != 42u);

  // Different seed produces a different permutation across a larger set
  Artwork big1[16], big2[16];
  for (size_t i = 0; i < 16; ++i) {
    char id[8];
    std::snprintf(id, sizeof(id), "%zu", i + 1);
    big1[i] = make_art("KT1RJ6PbjHpwc3M5rw5s2Nbmefwbuwbdxton", id, id, "fa2", "image/jpeg", "", 500, 500, 100, static_cast<uint32_t>(i), static_cast<uint32_t>(i));
    big2[i] = big1[i];
  }
  uint32_t r1 = 1u, r2 = 99999u;
  sort_artworks(big1, 16, SortMethod::RANDOM, r1);
  sort_artworks(big2, 16, SortMethod::RANDOM, r2);
  bool differs = false;
  for (size_t i = 0; i < 16; ++i) {
    if (std::strcmp(big1[i].token_id, big2[i].token_id) != 0) differs = true;
  }
  assert(differs);

  // TzKT sort params mapping
  assert(std::strcmp(tzkt_sort_params(SortMethod::NEWEST).dir, "desc") == 0);
  assert(std::strcmp(tzkt_sort_params(SortMethod::OLDEST).dir, "asc") == 0);
  assert(std::strcmp(tzkt_sort_params(SortMethod::POPULAR).field, "transfersCount") == 0);
}

static void test_formatters_and_utf8() {
  assert(short_address("tz1Wn4Wc6d6jieFpj2DJaNEC7HXcwKexW2By") == "tz1W...W2By");
  assert(short_address("short") == "short");
  assert(short_address("").empty());

  assert(format_file_size(0).empty());
  assert(format_file_size(512) == "512 B");
  assert(format_file_size(348194) == "340 KB");
  assert(format_file_size(2621440) == "2.5 MB");

  assert(format_dimensions(1024, 768) == "1024x768");
  assert(format_dimensions(0, 768).empty());

  assert(std::strcmp(standard_label("fa2"), "FA2") == 0);
  assert(std::strcmp(standard_label("FA1.2"), "FA1.2") == 0);
  assert(std::strcmp(standard_label("unknown"), "") == 0);

  assert(std::strcmp(media_badge_key(MediaKind::STILL), "media_still") == 0);
  assert(std::strcmp(media_badge_key(MediaKind::GIF), "media_gif") == 0);
  assert(std::strcmp(media_badge_key(MediaKind::VIDEO), "media_video") == 0);
  assert(std::strcmp(media_badge_key(MediaKind::INTERACTIVE), "media_interactive") == 0);

  assert(parse_u32("348194") == 348194U);
  assert(parse_u32("  42 ") == 42U);
  assert(parse_u32("abc") == 0U);
  assert(parse_u32(nullptr) == 0U);

  // UTF-8 safe copy never splits a multi-byte sequence
  char small[6];
  copy_utf8(small, sizeof(small), "abcd\xc3\xa9");  // "abcdé" -> truncated before 2-byte é
  assert(std::strcmp(small, "abcd") == 0);

  char trimmed[16];
  copy_trimmed(trimmed, sizeof(trimmed), "  hello  \t\n");
  assert(std::strcmp(trimmed, "hello") == 0);
}

static void test_wallet_profile_normalization() {
  const char *wallet = "tz1Wn4Wc6d6jieFpj2DJaNEC7HXcwKexW2By";
  char out[48];

  // Control characters stripped and whitespace trimmed
  assert(normalize_profile_name(out, sizeof(out), "  \x01meridian.tez\n\t ", wallet));
  assert(std::strcmp(out, "meridian.tez") == 0);

  // Reject empty, null, undefined, self-address, or any raw Tezos address
  assert(!normalize_profile_name(out, sizeof(out), "", wallet));
  assert(!normalize_profile_name(out, sizeof(out), nullptr, wallet));
  assert(!normalize_profile_name(out, sizeof(out), "   \x07  ", wallet));
  assert(!normalize_profile_name(out, sizeof(out), "null", wallet));
  assert(!normalize_profile_name(out, sizeof(out), "Undefined", wallet));
  assert(!normalize_profile_name(out, sizeof(out), wallet, wallet));
  assert(!normalize_profile_name(out, sizeof(out), "tz1Qi77tcJn9foeHHP1QHj6UX1m1vLVLMbuY", wallet));
  assert(!normalize_profile_name(out, sizeof(out), "KT1RJ6PbjHpwc3M5rw5s2Nbmefwbuwbdxton", wallet));

  // UTF-8 safe truncation does not split a multi-byte character
  char tiny[6];
  assert(normalize_profile_name(tiny, sizeof(tiny), "abcd\xc3\xa9", wallet));
  assert(std::strcmp(tiny, "abcd") == 0);

  // Priority chain: primary_domain (.tez / TED reverse) > hack_domain (.hack.tez) > tzkt_alias > empty
  WalletProfile p;
  copy_utf8(p.address, sizeof(p.address), wallet);
  assert(resolve_profile_display_name(p).empty());

  copy_utf8(p.tzkt_alias, sizeof(p.tzkt_alias), "Studio Alias");
  assert(resolve_profile_display_name(p) == "Studio Alias");

  copy_utf8(p.hack_domain, sizeof(p.hack_domain), "meridian.hack.tez");
  assert(resolve_profile_display_name(p) == "meridian.hack.tez");

  copy_utf8(p.primary_domain, sizeof(p.primary_domain), "meridian.tez");
  assert(resolve_profile_display_name(p) == "meridian.tez");

  // format_artist_name handles empty, already-named creator, matched profile, mismatched profile, and fallback
  Artwork art = make_art("KT1RJ6PbjHpwc3M5rw5s2Nbmefwbuwbdxton", "1", "Work", "fa2", "image/jpeg", "", 500, 500, 100, 1, 1);
  assert(format_artist_name(art, nullptr, "Unknown artist") == "Unknown artist");

  copy_utf8(art.creator, sizeof(art.creator), "  Ada Lovelace  ");
  assert(format_artist_name(art, &p, "Unknown artist") == "Ada Lovelace");

  copy_utf8(art.creator, sizeof(art.creator), wallet);
  assert(format_artist_name(art, nullptr, "Unknown artist") == "tz1W...W2By");
  assert(format_artist_name(art, &p, "Unknown artist") == "meridian.tez");

  WalletProfile other;
  copy_utf8(other.address, sizeof(other.address), "tz2FktQq7TMVioRJHqDBAx1WmEnCpRcUnv7Y");
  copy_utf8(other.primary_domain, sizeof(other.primary_domain), "wrong.tez");
  assert(format_artist_name(art, &other, "Unknown artist") == "tz1W...W2By");

  // Stage-2 alias fallback trigger
  WalletProfile wf;
  copy_utf8(wf.address, sizeof(wf.address), wallet);
  assert(!profile_needs_alias_fallback(wf));
  wf.domain_done = true;
  assert(profile_needs_alias_fallback(wf));
  wf.alias_pending = true;
  assert(!profile_needs_alias_fallback(wf));
  wf.alias_pending = false;
  copy_utf8(wf.hack_domain, sizeof(wf.hack_domain), "fallback.hack.tez");
  assert(!profile_needs_alias_fallback(wf));
  wf.hack_domain[0] = '\0';
  wf.alias_done = true;
  assert(!profile_needs_alias_fallback(wf));

  // Staleness check including uint32_t millis() wraparound
  WalletProfile sp;
  assert(!profile_is_stale(sp, 5000U, 1000U));
  sp.updated_ms = 1000U;
  assert(!profile_is_stale(sp, 1999U, 1000U));
  assert(profile_is_stale(sp, 2000U, 1000U));
  sp.updated_ms = 0xFFFFFF00U;
  assert(!profile_is_stale(sp, 0x000000FFU, 0x200U));
  assert(profile_is_stale(sp, 0x00000100U, 0x200U));
}

static void test_aleatory_support() {
  assert(is_aleatory_symbol("ALEA"));
  assert(is_aleatory_symbol(" alea "));
  assert(!is_aleatory_symbol("OBJKT"));
  assert(!is_aleatory_symbol(""));
  assert(!is_aleatory_symbol(nullptr));

  assert(classify_media("", "", "ALEA") == MediaKind::STILL);
  assert(classify_media("", "", "alea") == MediaKind::STILL);
  assert(classify_media("", "", "") == MediaKind::UNKNOWN);
  assert(classify_media("image/gif", "", "ALEA") == MediaKind::GIF);

  Artwork alea;
  copy_utf8(alea.contract, sizeof(alea.contract), "KT1AgAnZBSaTueavJT3AbUqCz3YwqkXSUZvY");
  copy_utf8(alea.token_id, sizeof(alea.token_id), "0");
  copy_utf8(alea.title, sizeof(alea.title), "Boring 9X9 #1");
  copy_utf8(alea.standard, sizeof(alea.standard), "fa2");
  alea.is_aleatory = is_aleatory_symbol("ALEA");
  alea.width = 1000;
  alea.height = 1000;
  alea.media_kind = classify_media("", "", "ALEA");

  assert(matches_filter(alea, MediaFilter::ALL));
  assert(matches_filter(alea, MediaFilter::STILLS_AND_GIFS));
  assert(matches_filter(alea, MediaFilter::STILLS_ONLY));
  assert(std::strcmp(media_badge_key(alea), "media_aleatory") == 0);

  // Generator collection extraction from Aleatory title convention
  assert(extract_aleatory_collection("Boring 9X9 #1", "Aleatory") == "Boring 9X9");
  assert(extract_aleatory_collection("Prancer 3D #1 \xc2\xb7 Weroxie", "Aleatory") == "Prancer 3D");
  assert(extract_aleatory_collection("Algorithm - Mycelial Atlas #6", "Aleatory") ==
         "Algorithm - Mycelial Atlas");
  assert(extract_aleatory_collection("No Number", "Aleatory") == "Aleatory");
  assert(extract_aleatory_collection("", "Aleatory") == "Aleatory");
  assert(extract_aleatory_collection("No Number").empty());
  assert(artwork_collection_text(alea, "Aleatory") == "Boring 9X9");

  copy_utf8(alea.contract_alias, sizeof(alea.contract_alias), "Custom Alias");
  assert(artwork_collection_text(alea) == "Custom Alias");
  alea.contract_alias[0] = '\0';

  // 3-tier fallback ladder: aleatory.art/api/thumb -> Objkt primary -> Objkt alternate -> NONE
  assert(pick_rendition(alea, 400, 400, 0) == Rendition::ALEATORY_THUMB);
  assert(pick_rendition(alea, 400, 400, 1) == Rendition::THUMB400);
  assert(pick_rendition(alea, 400, 400, 2) == Rendition::THUMB288);
  assert(pick_rendition(alea, 400, 400, 3) == Rendition::NONE);

  assert(pick_rendition(alea, 200, 200, 0) == Rendition::ALEATORY_THUMB);
  assert(pick_rendition(alea, 200, 200, 1) == Rendition::THUMB288);
  assert(pick_rendition(alea, 200, 200, 2) == Rendition::THUMB400);
  assert(pick_rendition(alea, 200, 200, 3) == Rendition::NONE);

  assert(build_media_url(alea, Rendition::ALEATORY_THUMB) ==
         "https://aleatory.art/api/thumb/KT1AgAnZBSaTueavJT3AbUqCz3YwqkXSUZvY/0");
}

static void test_clock_overlay_helpers() {
  // Scrim parsing and day/night opacity
  assert(parse_clock_scrim("none") == ClockScrim::NONE);
  assert(parse_clock_scrim("LIGHT") == ClockScrim::LIGHT);
  assert(parse_clock_scrim("medium") == ClockScrim::MEDIUM);
  assert(parse_clock_scrim("Dark") == ClockScrim::DARK);
  assert(parse_clock_scrim("unknown") == ClockScrim::MEDIUM);
  assert(parse_clock_scrim(nullptr) == ClockScrim::MEDIUM);

  assert(clock_scrim_opacity(ClockScrim::NONE, false) == 0);
  assert(clock_scrim_opacity(ClockScrim::NONE, true) == 0);
  assert(clock_scrim_opacity(ClockScrim::LIGHT, false) == 85);
  assert(clock_scrim_opacity(ClockScrim::LIGHT, true) == 110);
  assert(clock_scrim_opacity(ClockScrim::MEDIUM, false) == 130);
  assert(clock_scrim_opacity(ClockScrim::MEDIUM, true) == 155);
  assert(clock_scrim_opacity(ClockScrim::DARK, false) == 180);
  assert(clock_scrim_opacity(ClockScrim::DARK, true) == 200);

  // 24h / 12h clock splitting + optional seconds + clamping
  ClockParts p1 = split_clock_text("14:05", 32, false);
  assert(std::strcmp(p1.digits, "14:05") == 0);
  assert(std::strcmp(p1.ampm, "") == 0);

  ClockParts p2 = split_clock_text("14:05", 7, true);
  assert(std::strcmp(p2.digits, "14:05:07") == 0);
  assert(std::strcmp(p2.ampm, "") == 0);

  ClockParts p3 = split_clock_text("2:05 PM", 45, false);
  assert(std::strcmp(p3.digits, "2:05") == 0);
  assert(std::strcmp(p3.ampm, "PM") == 0);

  ClockParts p4 = split_clock_text(" 12:34 AM ", 99, true);
  assert(std::strcmp(p4.digits, "12:34:59") == 0);
  assert(std::strcmp(p4.ampm, "AM") == 0);

  ClockParts p5 = split_clock_text("9:01 PM", -5, true);
  assert(std::strcmp(p5.digits, "9:01:00") == 0);
  assert(std::strcmp(p5.ampm, "PM") == 0);

  ClockParts p6 = split_clock_text(nullptr, 10, true);
  assert(p6.digits[0] == '\0' && p6.ampm[0] == '\0');
  ClockParts p7 = split_clock_text("   ", 10, true);
  assert(p7.digits[0] == '\0' && p7.ampm[0] == '\0');

  // Relative age classification (language-free; strings come from translations/)
  RelativeAge a0 = compute_relative_age(1000, 0);
  assert(a0.unit == AgeUnit::NOW && a0.value == 0);
  RelativeAge a1 = compute_relative_age(1000, 1200);
  assert(a1.unit == AgeUnit::NOW && a1.value == 0);
  RelativeAge a2 = compute_relative_age(1059, 1000);
  assert(a2.unit == AgeUnit::NOW && a2.value == 0);
  RelativeAge a3 = compute_relative_age(1060, 1000);
  assert(a3.unit == AgeUnit::MINUTES && a3.value == 1);
  RelativeAge a4 = compute_relative_age(1300, 1000);
  assert(a4.unit == AgeUnit::MINUTES && a4.value == 5);
  RelativeAge a5 = compute_relative_age(4600, 1000);
  assert(a5.unit == AgeUnit::HOURS && a5.value == 1);
  RelativeAge a6 = compute_relative_age(1000 + 86400U * 2U, 1000);
  assert(a6.unit == AgeUnit::DAYS && a6.value == 2);

  // Wallet sort params use lastTime on /v1/tokens/balances
  const SortParams w_old = tzkt_wallet_sort_params(SortMethod::OLDEST);
  assert(std::strcmp(w_old.dir, "asc") == 0 && std::strcmp(w_old.field, "lastTime") == 0);
  const SortParams w_new = tzkt_wallet_sort_params(SortMethod::NEWEST);
  assert(std::strcmp(w_new.dir, "desc") == 0 && std::strcmp(w_new.field, "lastTime") == 0);
  const SortParams w_pop = tzkt_wallet_sort_params(SortMethod::POPULAR);
  assert(std::strcmp(w_pop.dir, "desc") == 0 && std::strcmp(w_pop.field, "transfersCount") == 0);
}

static void test_memory_timeouts_and_status() {
  static_assert(sizeof(Artwork) <= 224, "Artwork struct must remain compact for low-RAM boards");
  assert(max_deck_items(true) == kMaxDeckItemsPsram);
  assert(max_deck_items(false) == kMaxDeckItemsLowRam);
  assert(max_deck_items(false) < max_deck_items(true));
  assert(max_profile_cache(true) == kMaxProfileCachePsram);
  assert(max_profile_cache(false) == kMaxProfileCacheLowRam);
  assert(max_profile_cache(false) < max_profile_cache(true));

  // Wraparound-safe profile request timeout
  assert(!request_timed_out(0U, 50000U, 15000U));
  assert(!request_timed_out(1000U, 15999U, 15000U));
  assert(request_timed_out(1000U, 16000U, 15000U));
  assert(!request_timed_out(0xFFFFF000U, 0x00000100U, 0x2000U));
  assert(request_timed_out(0xFFFFF000U, 0x00001000U, 0x2000U));

  // Status message state machine (including empty wallet -> empty_collection)
  assert(std::strcmp(status_message_key(false, false, "", false, false, 0, false),
                     "empty_setup") == 0);
  assert(std::strcmp(status_message_key(false, true, "", false, false, 0, false),
                     "invalid_source") == 0);
  assert(std::strcmp(status_message_key(true, false, "failed", false, false, 0, false),
                     "failed") == 0);
  assert(std::strcmp(status_message_key(true, false, "not_filled", true, false, 0, false),
                     "loading") == 0);
  assert(std::strcmp(status_message_key(true, false, "asking", true, false, 0, false),
                     "loading") == 0);
  assert(std::strcmp(status_message_key(true, false, "", false, false, 0, false),
                     "loading") == 0);
  assert(std::strcmp(status_message_key(true, false, "", true, false, 0, false),
                     "empty_collection") == 0);
  assert(std::strcmp(status_message_key(true, false, "too_large", false, false, 0, false),
                     "failed") == 0);
  assert(std::strcmp(status_message_key(true, false, "", true, true, 0, false),
                     "no_matches") == 0);
  assert(std::strcmp(status_message_key(true, false, "", true, true, 2, true),
                     "image_unavailable") == 0);
  assert(std::strcmp(status_message_key(true, false, "", true, true, 2, false),
                     "") == 0);
}

int main() {
  test_classify_address();
  test_media_and_filters();
  test_dimensions_and_rendition();
  test_sort_and_dedup();
  test_formatters_and_utf8();
  test_wallet_profile_normalization();
  test_aleatory_support();
  test_clock_overlay_helpers();
  test_memory_timeouts_and_status();
  std::puts("test_tezzera_model: ALL PASSED");
  return 0;
}
