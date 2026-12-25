#include "tezzera.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

#include "esphome/core/hal.h"

namespace esphome::tezzera {

using tessera::Font;
namespace ui = tessera::ui;

static constexpr uint32_t kIconPalette = 0xF03D8;
static constexpr uint32_t kIconChevronLeft = 0xF0141;
static constexpr uint32_t kIconChevronRight = 0xF0142;
static constexpr uint32_t kIconShuffle = 0xF049F;
static constexpr uint32_t kIconAlert = 0xF05D6;
static constexpr uint32_t kIconSkipNext = 0xF04AD;
static constexpr uint32_t kRefreshMs = 10U * 60U * 1000U;
static constexpr uint32_t kProfileTtlMs = 60U * 60U * 1000U;
static constexpr uint32_t kProfileReqTimeoutMs = 15U * 1000U;
static constexpr size_t kMaxInFlightProfiles = 4;

static bool has_psram_memory() {
  const auto &caps = hw::caps();
  return ui::pictures() && (caps.psram_bytes > 0 || caps.internal_bytes == 0);
}

struct SourceAddr {
  char value[44] = {};
};

struct PendingTag {
  uint32_t req_id = 0;
  uint32_t gen = 0;
  bool is_contract = false;
  char source[44] = {};
};

static bool parse_artwork_item(JsonObjectConst obj, ArtworkOrigin origin, Artwork &out) {
  out = Artwork{};
  copy_trimmed(out.contract, sizeof(out.contract), obj["c"] | "");
  copy_trimmed(out.token_id, sizeof(out.token_id), obj["id"] | "");
  if (!out.contract[0] || !out.token_id[0]) return false;

  copy_trimmed(out.contract_alias, sizeof(out.contract_alias), obj["ca"] | "");
  copy_trimmed(out.standard, sizeof(out.standard), obj["std"] | "");
  copy_trimmed(out.title, sizeof(out.title), obj["n"] | "");
  copy_trimmed(out.creator, sizeof(out.creator), obj["cr"] | "");

  char symbol[16] = {};
  char primary_mime[36] = {};
  char secondary_mime[36] = {};
  copy_trimmed(symbol, sizeof(symbol), obj["sym"] | "");
  copy_trimmed(primary_mime, sizeof(primary_mime), obj["m0"] | "");
  copy_trimmed(secondary_mime, sizeof(secondary_mime), obj["m1"] | "");
  out.is_aleatory = is_aleatory_symbol(symbol);

  const char *dim = obj["d0"] | "";
  parse_dimensions(dim, out.width, out.height);

  if (obj["s0"].is<const char *>()) {
    out.file_size = parse_u32(obj["s0"].as<const char *>());
  } else if (obj["s0"].is<uint32_t>() || obj["s0"].is<int>()) {
    const int64_t v = obj["s0"].as<int64_t>();
    out.file_size = v > 0 ? static_cast<uint32_t>(std::min<int64_t>(v, 0xFFFFFFFFLL)) : 0U;
  }

  out.timestamp = obj["t"] | 0U;
  out.transfers = static_cast<uint32_t>(std::max(0, obj["tx"] | 0));
  out.media_kind = classify_media(primary_mime, secondary_mime, symbol);
  out.origin = origin;
  if (out.is_aleatory && out.width == 0 && out.height == 0) {
    out.width = 1000;
    out.height = 1000;
  }
  return true;
}

static void erase_by_origin(tessera::List<Artwork> &deck, ArtworkOrigin origin) {
  for (size_t i = 0; i < deck.size();) {
    if (deck[i].origin == origin) {
      deck.erase(deck.begin() + static_cast<ptrdiff_t>(i));
    } else {
      ++i;
    }
  }
}

static bool merge_artwork_array(JsonArrayConst arr, ArtworkOrigin origin, MediaFilter filter,
                                size_t max_items, tessera::List<Artwork> &deck, bool &saw_any) {
  bool added = false;
  saw_any = false;
  for (JsonObjectConst obj : arr) {
    Artwork art;
    if (!parse_artwork_item(obj, origin, art)) continue;
    saw_any = true;
    if (!matches_filter(art, filter)) continue;
    bool exists = false;
    for (size_t j = 0; j < deck.size(); ++j) {
      if (std::strcmp(deck[j].contract, art.contract) == 0 &&
          std::strcmp(deck[j].token_id, art.token_id) == 0) {
        exists = true;
        break;
      }
    }
    if (!exists && deck.size() < max_items) {
      deck.push_back(art);
      added = true;
    }
  }
  return added;
}

static std::string artist_or_short(const Artwork &art, const TezzeraPlugin *plugin) {
  return plugin->resolve_artist_name(art);
}

static std::string subtitle_text(const Artwork &art, const TezzeraPlugin *plugin) {
  std::string out = artist_or_short(art, plugin);
  const char *badge = plugin->text(media_badge_key(art));
  if (badge && badge[0] && (art.is_aleatory || art.media_kind != MediaKind::STILL)) {
    if (!out.empty()) out += " | ";
    out += badge;
  }
  return out;
}

static std::string localized_relative_age(const tessera::Plugin *plugin, uint32_t now_epoch,
                                            uint32_t since_epoch) {
  const RelativeAge age = compute_relative_age(now_epoch, since_epoch);
  switch (age.unit) {
    case AgeUnit::NOW:
      return plugin->text("ago_now");
    case AgeUnit::MINUTES:
      return tessera::format(plugin->text("ago_minutes"), static_cast<long>(age.value));
    case AgeUnit::HOURS:
      return tessera::format(plugin->text("ago_hours"), static_cast<long>(age.value));
    case AgeUnit::DAYS:
      return tessera::format(plugin->text("ago_days"), static_cast<long>(age.value));
  }
  return plugin->text("ago_now");
}

static void sort_list(tessera::List<Artwork> &list, SortMethod sort, uint32_t &rng) {
  if (list.size() > 1) {
    sort_artworks(list.data(), list.size(), sort, rng);
  }
}

static void read_source_options(JsonArrayConst arr, AddressKind wanted,
                                tessera::List<SourceAddr> &valid_out, bool &saw_invalid) {
  valid_out.clear();
  for (JsonVariantConst v : arr) {
    const char *raw = v.as<const char *>();
    if (!raw || !raw[0]) continue;
    SourceAddr addr;
    copy_trimmed(addr.value, sizeof(addr.value), raw);
    if (!addr.value[0]) continue;
    if (classify_address(addr.value) == wanted) {
      bool dup = false;
      for (size_t i = 0; i < valid_out.size(); ++i) {
        if (std::strcmp(valid_out[i].value, addr.value) == 0) {
          dup = true;
          break;
        }
      }
      if (!dup) valid_out.push_back(addr);
    } else {
      saw_invalid = true;
    }
  }
}

static uint32_t mix_seed(uint32_t a, uint32_t b) {
  uint32_t x = a ^ (b + 0x9E3779B9U + (a << 6) + (a >> 2));
  return x == 0 ? 0x51A7C0DEU : x;
}

static uint32_t send_contract_fetch(const tessera::Plugin *plugin, const char *contract,
                                    SortMethod sort) {
  const SortParams sp = tzkt_sort_params(sort);
  JsonDocument req;
  req["ask"] = "fetch:contract_tokens";
  req["data"]["contract"] = contract;
  req["data"]["sort_dir"] = sp.dir;
  req["data"]["sort_field"] = sp.field;
  return tessera::send(plugin, req.as<JsonObjectConst>());
}

static uint32_t send_wallet_fetch(const tessera::Plugin *plugin, const char *wallet,
                                  SortMethod sort) {
  const SortParams sp = tzkt_wallet_sort_params(sort);
  JsonDocument req;
  req["ask"] = "fetch:wallet_tokens";
  req["data"]["wallet"] = wallet;
  req["data"]["sort_dir"] = sp.dir;
  req["data"]["sort_field"] = sp.field;
  return tessera::send(plugin, req.as<JsonObjectConst>());
}

static uint32_t send_domain_resolve(const tessera::Plugin *plugin, const char *address) {
  JsonDocument req;
  req["ask"] = "fetch:resolve_domain";
  req["data"]["address"] = address;
  return tessera::send(plugin, req.as<JsonObjectConst>());
}

static uint32_t send_alias_resolve(const tessera::Plugin *plugin, const char *address) {
  JsonDocument req;
  req["ask"] = "fetch:account_alias";
  req["data"]["address"] = address;
  return tessera::send(plugin, req.as<JsonObjectConst>());
}

static std::string status_line(const tessera::Plugin *plugin, bool has_valid_sources,
                               bool saw_invalid, const char *wait, bool received_response,
                               bool has_any_data, size_t filtered_count, bool img_failed) {
  const char *key = status_message_key(has_valid_sources, saw_invalid, wait, received_response,
                                       has_any_data, filtered_count, img_failed);
  if (key && key[0]) return plugin->text(key);
  return std::string();
}

static bool rect_contains(int x, int y, int w, int h, int px, int py) {
  return px >= x && px < x + w && py >= y && py < y + h;
}

// ============================================================================
// TezzeraArtTile: 1x1 up to 4x4 and full-page Tezos art view
// ============================================================================
class TezzeraArtTile : public tessera::Tile {
 public:
  explicit TezzeraArtTile(TezzeraPlugin *plugin) : plugin_(plugin) {}

  ~TezzeraArtTile() override {
    plugin_->detach_deck_source(this);
    plugin_->unsubscribe_profiles(this);
    plugin_->unsubscribe(this);
  }

  void create(const tessera::TileContext &c) override {
    width_ = c.width;
    height_ = c.height;
    tile_index_ = c.tile;
    full_ = c.full;
    has_pictures_ = ui::pictures();
    max_items_ = max_deck_items(has_psram_memory());
    last_nonce_ = plugin_->advance_nonce();
    rng_state_ = mix_seed(esphome::millis() ^ static_cast<uint32_t>(c.tile + 1),
                          static_cast<uint32_t>(width_ * 31 + height_));

    read_source_options(c.options["wallets"].as<JsonArrayConst>(), AddressKind::WALLET,
                        wallets_, invalid_source_);
    read_source_options(c.options["contracts"].as<JsonArrayConst>(), AddressKind::CONTRACT,
                        contracts_, invalid_source_);
    sort_ = parse_sort(c.options["sort"] | "newest");
    interval_ = std::max(0, std::min(3600, c.options["interval"] | 60));
    filter_ = parse_media_filter(c.options["media"] | "all");
    cover_ = std::string(c.options["fit"] | "cover") != "contain";
    show_caption_ = c.options["caption"] | true;
    slide_ = std::string(c.options["transition"] | "slide") != "none";

    plugin_->subscribe(this, &TezzeraArtTile::route_message);
    plugin_->subscribe_profiles(this, &TezzeraArtTile::route_profile);

    // Compact layout thresholds prevent clipping/overlaps on tiny CYD 1x1 cells.
    const int title_h = ui::line_height(Font::BODY);
    const int meta_h = ui::line_height(Font::BODY);
    compact_ = height_ < ui::px(88) || width_ < ui::px(96);

    if (has_pictures_) {
      place_ = ui::picture(c.parent, tessera::Placeholder::NONE);
      lv_obj_set_size(place_, width_, height_);
      lv_obj_set_pos(place_, 0, 0);

      if (show_caption_ && !compact_) {
        const bool two_line = height_ >= ui::px(140);
        const Font title_font = height_ >= ui::px(220) ? Font::TITLE : Font::BODY;
        const int cap_title_h = ui::line_height(title_font);
        const int pad = ui::px(6);
        const int sc_h = two_line ? (cap_title_h + meta_h + pad * 2) : (cap_title_h + pad * 2);
        scrim_ = ui::block(c.parent, theme::CAMERA_PAGE);
        lv_obj_set_size(scrim_, width_, sc_h);
        lv_obj_set_pos(scrim_, 0, height_ - sc_h);
        lv_obj_set_style_radius(scrim_, 0, 0);

        const int text_w = std::max(1, width_ - pad * 2);
        title_ = ui::label(scrim_, title_font, theme::CAMERA_INK);
        lv_obj_set_width(title_, text_w);
        lv_obj_set_pos(title_, pad, pad);
        ui::marquee(title_, true);

        if (two_line) {
          meta_ = ui::label(scrim_, Font::BODY, theme::CAMERA_INK);
          lv_obj_set_width(meta_, text_w);
          lv_obj_set_pos(meta_, pad, pad + cap_title_h);
        }
        lv_obj_add_flag(scrim_, LV_OBJ_FLAG_HIDDEN);
      }
    } else {
      // No-picture board (e.g., CYD): clean editorial art placard using theme roles.
      const int pad = ui::px(6);
      const int iw = std::max(1, width_ - pad * 2);
      const bool spacious = height_ >= ui::line_height(Font::TITLE) + meta_h * 3 + ui::px(18);
      if (spacious) {
        icon_ = ui::label(c.parent, Font::ICON_SMALL, theme::ACCENT);
        lv_obj_set_pos(icon_, pad, pad);
        ui::set_text(icon_, ui::icon(kIconPalette));

        const int top_h = ui::line_height(Font::ICON_SMALL);
        const int title_y = pad + top_h + ui::px(2);
        title_ = ui::label(c.parent, Font::TITLE, theme::INK);
        lv_obj_set_width(title_, iw);
        lv_obj_set_pos(title_, pad, title_y);
        ui::marquee(title_, true);

        const int sub_y = title_y + ui::line_height(Font::TITLE) + ui::px(2);
        if (sub_y + meta_h + ui::px(2) < height_ - pad - meta_h) {
          sub_meta_ = ui::label(c.parent, Font::BODY, theme::MUTED);
          lv_obj_set_width(sub_meta_, iw);
          lv_obj_set_pos(sub_meta_, pad, sub_y);
        }

        meta_ = ui::label(c.parent, Font::BODY, theme::MUTED);
        lv_obj_set_width(meta_, iw);
        lv_obj_set_pos(meta_, pad, height_ - pad - meta_h);
      } else {
        title_ = ui::label(c.parent, Font::BODY, theme::INK);
        lv_obj_set_width(title_, iw);
        lv_obj_set_pos(title_, pad, (height_ - title_h) / 2);
        ui::marquee(title_, true);
      }
    }

    // Centered status note for setup/loading/filter-empty/fallback states.
    const int note_w = std::max(1, width_ - ui::px(12));
    const int note_h = ui::line_height(Font::BODY) * 2;
    note_ = ui::text(c.parent, Font::BODY, theme::MUTED);
    lv_obj_set_width(note_, note_w);
    lv_obj_set_height(note_, std::min(note_h, std::max(ui::line_height(Font::BODY), height_ - ui::px(4))));
    lv_obj_set_style_text_align(note_, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_pos(note_, ui::px(6), std::max(0, (height_ - note_h) / 2));

    // Only show "no pictures" message? No — placard mode works great on CYD!
    render();
  }

  void on_state(JsonObjectConst data) override {
    wait_ = data["wait"] | "";
    stale_ = data["stale"] | false;

    if (data["items"].is<JsonArrayConst>()) {
      if (wait_.empty()) received_wallet_feed_ = true;
      if (!received_sorted_wallet_) {
        char cur_contract[40] = {};
        char cur_token[24] = {};
        save_current(cur_contract, sizeof(cur_contract), cur_token, sizeof(cur_token));
        erase_by_origin(deck_, ArtworkOrigin::WALLET_FEED);
        bool saw_any = false;
        merge_artwork_array(data["items"].as<JsonArrayConst>(), ArtworkOrigin::WALLET_FEED,
                            filter_, max_items_, deck_, saw_any);
        saw_wallet_items_ = saw_any;
        finalize_deck(cur_contract, cur_token);
      }
    }

    if (!requested_once_) {
      requested_once_ = true;
      request_extra_sources();
    }
    render();
  }

  void on_picture(lv_obj_t *place, tessera::PictureState state) override {
    if (!place || place != place_ || deck_.empty()) return;
    if (state == tessera::PictureState::SHOWN) {
      img_failed_ = false;
      if (note_) lv_obj_add_flag(note_, LV_OBJ_FLAG_HIDDEN);
      return;
    }
    // Try next fallback tier (aleatory.art/api/thumb -> thumb400 <-> thumb288) before showing fallback text.
    const uint8_t next_attempt = static_cast<uint8_t>(rendition_attempt_ + 1);
    const Artwork &art = deck_[index_];
    const Rendition next = pick_rendition(art, width_, height_, next_attempt);
    if (next != Rendition::NONE) {
      rendition_attempt_ = next_attempt;
      ui::set_picture(place_, build_media_url(art, next),
                      cover_ ? tessera::Fit::COVER : tessera::Fit::CONTAIN);
      return;
    }
    img_failed_ = true;
    render_status_only();
  }

  void on_tick(uint32_t /*epoch*/) override {
    const uint32_t now = esphome::millis();

    // Honor global "Next artwork" button immediately.
    const uint32_t nonce = plugin_->advance_nonce();
    if (nonce != last_nonce_) {
      last_nonce_ = nonce;
      if (deck_.size() > 1) {
        step(1);
        return;
      }
    }

    // Periodic refresh for asked sources (contracts & sort-override wallets).
    if ((!contracts_.empty() || needs_wallet_sort_fetch()) &&
        now - last_fetch_ms_ >= kRefreshMs) {
      request_extra_sources();
    }

    // Automatic rotation when enabled and not globally paused.
    if (interval_ > 0 && !plugin_->paused() && deck_.size() > 1) {
      if (last_advance_ms_ == 0) last_advance_ms_ = now;
      if (now - last_advance_ms_ >= static_cast<uint32_t>(interval_) * 1000U) {
        step(1);
      }
    }
  }

  void on_theme() override {
    if (has_pictures_) {
      if (scrim_) ui::set_fill(scrim_, tessera::Tone::NORMAL, theme::CAMERA_PAGE);
      if (title_) ui::set_color(title_, theme::CAMERA_INK);
      if (meta_) ui::set_color(meta_, theme::CAMERA_INK);
    } else {
      if (icon_) ui::set_color(icon_, theme::ACCENT);
      if (title_) ui::set_color(title_, theme::INK);
      if (sub_meta_) ui::set_color(sub_meta_, theme::MUTED);
      if (meta_) ui::set_color(meta_, theme::MUTED);
    }
    if (note_) ui::set_color(note_, theme::MUTED);
  }

  void on_tap() override {
    if (deck_.empty()) return;
    // One tap, one thing: large tiles reserve left/right 20% for Prev/Next, center opens detail card.
    const tessera::Point pt = tessera::tap_point();
    const bool zone_nav = width_ >= ui::mm(22) && height_ >= ui::mm(18) && deck_.size() > 1;
    if (zone_nav && pt.x >= 0) {
      const int edge = width_ / 5;
      if (pt.x < edge) {
        step(-1);
        return;
      }
      if (pt.x >= width_ - edge) {
        step(1);
        return;
      }
    }
    open_detail();
  }

 private:
  static void route_message(void *owner, JsonObjectConst msg) {
    static_cast<TezzeraArtTile *>(owner)->handle_message(msg);
  }

  static void route_profile(void *owner, const char *address) {
    static_cast<TezzeraArtTile *>(owner)->on_profile_resolved(address);
  }

  void on_profile_resolved(const char *address) {
    if (!address || !meta_ || deck_.empty()) return;
    if (std::strcmp(deck_[index_].creator, address) == 0) {
      ui::set_text(meta_, subtitle_text(deck_[index_], plugin_));
    }
  }

  static void sync_from_card(void *source, int index, uint32_t rng_state,
                             const tessera::List<Artwork> &items) {
    auto *self = static_cast<TezzeraArtTile *>(source);
    self->rng_state_ = rng_state;
    self->deck_.clear();
    for (size_t i = 0; i < items.size(); ++i) self->deck_.push_back(items[i]);
    if (!self->deck_.empty()) {
      self->index_ = ((index % static_cast<int>(self->deck_.size())) +
                      static_cast<int>(self->deck_.size())) %
                     static_cast<int>(self->deck_.size());
    } else {
      self->index_ = 0;
    }
    self->last_advance_ms_ = esphome::millis();
    self->rendition_attempt_ = 0;
    self->img_failed_ = false;
    self->render();
  }

  bool needs_wallet_sort_fetch() const {
    return !wallets_.empty() && (sort_ == SortMethod::OLDEST || sort_ == SortMethod::POPULAR);
  }

  void request_extra_sources() {
    last_fetch_ms_ = esphome::millis();
    ++fetch_gen_;
    tags_.clear();

    for (size_t i = 0; i < contracts_.size(); ++i) {
      const uint32_t re = send_contract_fetch(plugin_, contracts_[i].value, sort_);
      if (re) {
        PendingTag tag;
        tag.req_id = re;
        tag.gen = fetch_gen_;
        tag.is_contract = true;
        copy_utf8(tag.source, sizeof(tag.source), contracts_[i].value);
        tags_.push_back(tag);
        plugin_->track_request(this, re);
      }
    }

    if (needs_wallet_sort_fetch()) {
      for (size_t i = 0; i < wallets_.size(); ++i) {
        const uint32_t re = send_wallet_fetch(plugin_, wallets_[i].value, sort_);
        if (re) {
          PendingTag tag;
          tag.req_id = re;
          tag.gen = fetch_gen_;
          tag.is_contract = false;
          copy_utf8(tag.source, sizeof(tag.source), wallets_[i].value);
          tags_.push_back(tag);
          plugin_->track_request(this, re);
        }
      }
    }
  }

  void handle_message(JsonObjectConst msg) {
    const uint32_t re = msg["re"] | 0U;
    if (!re) return;
    int found = -1;
    for (size_t i = 0; i < tags_.size(); ++i) {
      if (tags_[i].req_id == re) {
        found = static_cast<int>(i);
        break;
      }
    }
    if (found < 0 || tags_[found].gen != fetch_gen_) return;
    const bool is_contract = tags_[found].is_contract;
    const bool ok = msg["ok"] | false;
    if (ok && msg["result"]["items"].is<JsonArrayConst>()) {
      char cur_contract[40] = {};
      char cur_token[24] = {};
      save_current(cur_contract, sizeof(cur_contract), cur_token, sizeof(cur_token));
      bool saw_any = false;
      if (is_contract) {
        if (contract_gen_ != fetch_gen_) {
          erase_by_origin(deck_, ArtworkOrigin::CONTRACT);
          contract_gen_ = fetch_gen_;
          saw_contract_items_ = false;
        }
        merge_artwork_array(msg["result"]["items"].as<JsonArrayConst>(), ArtworkOrigin::CONTRACT,
                            filter_, max_items_, deck_, saw_any);
        if (saw_any) saw_contract_items_ = true;
        received_contract_ = true;
      } else {
        if (sorted_wallet_gen_ != fetch_gen_) {
          erase_by_origin(deck_, ArtworkOrigin::WALLET_FEED);
          erase_by_origin(deck_, ArtworkOrigin::SORTED_WALLET);
          sorted_wallet_gen_ = fetch_gen_;
          saw_sorted_wallet_items_ = false;
        }
        merge_artwork_array(msg["result"]["items"].as<JsonArrayConst>(),
                            ArtworkOrigin::SORTED_WALLET, filter_, max_items_, deck_, saw_any);
        if (saw_any) saw_sorted_wallet_items_ = true;
        received_sorted_wallet_ = true;
      }
      extra_responded_ = true;
      finalize_deck(cur_contract, cur_token);
      render();
    } else if (!extra_responded_) {
      extra_failed_ = true;
      render();
    }
  }

  void save_current(char *contract_out, size_t csz, char *token_out, size_t tsz) const {
    if (index_ >= 0 && static_cast<size_t>(index_) < deck_.size()) {
      copy_utf8(contract_out, csz, deck_[index_].contract);
      copy_utf8(token_out, tsz, deck_[index_].token_id);
    }
  }

  void finalize_deck(const char *cur_contract, const char *cur_token) {
    sort_list(deck_, sort_, rng_state_);
    index_ = 0;
    if (cur_contract && cur_contract[0]) {
      for (size_t i = 0; i < deck_.size(); ++i) {
        if (std::strcmp(deck_[i].contract, cur_contract) == 0 &&
            std::strcmp(deck_[i].token_id, cur_token) == 0) {
          index_ = static_cast<int>(i);
          break;
        }
      }
    }
    rendition_attempt_ = 0;
    img_failed_ = false;
  }

  void step(int delta) {
    if (deck_.empty()) return;
    const int n = static_cast<int>(deck_.size());
    int next = (index_ + delta) % n;
    if (next < 0) next += n;
    // When wrapping around in random mode, reshuffle for fresh discovery.
    if (sort_ == SortMethod::RANDOM && delta > 0 && next == 0 && n > 2) {
      sort_list(deck_, SortMethod::RANDOM, rng_state_);
    }
    if (has_pictures_ && slide_ && place_) {
      ui::slide_pictures(delta > 0 ? -width_ / 3 : width_ / 3, 280);
    }
    index_ = next;
    last_advance_ms_ = esphome::millis();
    rendition_attempt_ = 0;
    img_failed_ = false;
    render();
  }

  void open_detail() {
    if (deck_.empty()) return;
    plugin_->set_deck(this, deck_, index_, sort_, rng_state_, cover_,
                      &TezzeraArtTile::sync_from_card);
    const std::string title =
        deck_[index_].title[0] ? std::string(deck_[index_].title) : plugin_->text("detail_title");
    tessera::open_card(plugin_->plugin_id(), "artwork", "", tile_index_, title);
  }

  void render_status_only() {
    if (!note_) return;
    const bool has_valid = !wallets_.empty() || !contracts_.empty();
    const bool has_any_data =
        (received_sorted_wallet_ ? saw_sorted_wallet_items_ : saw_wallet_items_) ||
        saw_contract_items_ || !deck_.empty();
    const bool received_response =
        wallets_.empty() ? received_contract_
                         : (received_sorted_wallet_ || received_wallet_feed_ || received_contract_);
    const char *effective_wait = wait_.c_str();
    if (wallets_.empty()) {
      effective_wait = (extra_failed_ && !received_contract_) ? "failed" : "";
    } else if (extra_failed_ && !saw_wallet_items_ && !saw_sorted_wallet_items_) {
      effective_wait = "failed";
    }
    const std::string msg = status_line(plugin_, has_valid, invalid_source_, effective_wait,
                                        received_response, has_any_data, deck_.size(), img_failed_);
    if (!msg.empty()) {
      ui::set_text(note_, msg);
      lv_obj_remove_flag(note_, LV_OBJ_FLAG_HIDDEN);
    } else {
      lv_obj_add_flag(note_, LV_OBJ_FLAG_HIDDEN);
    }
  }

  void render() {
    const bool has_valid = !wallets_.empty() || !contracts_.empty();
    if (!has_valid || deck_.empty()) {
      if (place_) ui::set_picture(place_, "", cover_ ? tessera::Fit::COVER : tessera::Fit::CONTAIN);
      if (scrim_) lv_obj_add_flag(scrim_, LV_OBJ_FLAG_HIDDEN);
      if (!has_pictures_) {
        if (title_) ui::set_text(title_, "");
        if (sub_meta_) ui::set_text(sub_meta_, "");
        if (meta_) ui::set_text(meta_, "");
      }
      render_status_only();
      return;
    }

    const Artwork &art = deck_[index_];
    plugin_->ensure_profile(art.creator);
    const std::string title = art.title[0] ? std::string(art.title) : plugin_->text("untitled");
    const std::string sub = subtitle_text(art, plugin_);

    if (has_pictures_ && place_) {
      const Rendition r = pick_rendition(art, width_, height_, rendition_attempt_);
      const std::string url = build_media_url(art, r);
      if (!url.empty()) {
        ui::set_picture(place_, url, cover_ ? tessera::Fit::COVER : tessera::Fit::CONTAIN);
      } else {
        img_failed_ = true;
      }
      if (scrim_) {
        lv_obj_remove_flag(scrim_, LV_OBJ_FLAG_HIDDEN);
        if (title_) ui::set_text(title_, title);
        if (meta_) ui::set_text(meta_, sub);
      }
      if (img_failed_) {
        render_status_only();
      } else if (note_) {
        lv_obj_add_flag(note_, LV_OBJ_FLAG_HIDDEN);
      }
    } else {
      if (note_) lv_obj_add_flag(note_, LV_OBJ_FLAG_HIDDEN);
      if (title_) ui::set_text(title_, title);
      if (sub_meta_) {
        std::string col = artwork_collection_text(art, plugin_->text("media_aleatory"));
        if (art.token_id[0]) {
          if (!col.empty()) col += "  ";
          col += plugin_->text("token_prefix");
          col += art.token_id;
        }
        ui::set_text(sub_meta_, col);
      }
      if (meta_) ui::set_text(meta_, sub);
    }
  }

  TezzeraPlugin *plugin_ = nullptr;
  int width_ = 0;
  int height_ = 0;
  int tile_index_ = -1;
  bool full_ = false;
  bool has_pictures_ = false;
  bool compact_ = false;
  bool cover_ = true;
  bool show_caption_ = true;
  bool slide_ = true;
  bool invalid_source_ = false;
  bool stale_ = false;
  bool requested_once_ = false;
  bool extra_responded_ = false;
  bool extra_failed_ = false;
  bool received_wallet_feed_ = false;
  bool received_sorted_wallet_ = false;
  bool received_contract_ = false;
  bool saw_wallet_items_ = false;
  bool saw_sorted_wallet_items_ = false;
  bool saw_contract_items_ = false;
  bool img_failed_ = false;
  size_t max_items_ = kMaxDeckItemsLowRam;
  SortMethod sort_ = SortMethod::NEWEST;
  MediaFilter filter_ = MediaFilter::ALL;
  int interval_ = 60;
  int index_ = 0;
  uint8_t rendition_attempt_ = 0;
  uint32_t rng_state_ = 0x51A7C0DEU;
  uint32_t last_nonce_ = 0;
  uint32_t last_advance_ms_ = 0;
  uint32_t last_fetch_ms_ = 0;
  uint32_t fetch_gen_ = 0;
  uint32_t contract_gen_ = 0;
  uint32_t sorted_wallet_gen_ = 0;

  tessera::Text wait_;
  tessera::List<SourceAddr> wallets_;
  tessera::List<SourceAddr> contracts_;
  tessera::List<PendingTag> tags_;
  tessera::List<Artwork> deck_;

  lv_obj_t *place_ = nullptr;
  lv_obj_t *scrim_ = nullptr;
  lv_obj_t *icon_ = nullptr;
  lv_obj_t *title_ = nullptr;
  lv_obj_t *sub_meta_ = nullptr;
  lv_obj_t *meta_ = nullptr;
  lv_obj_t *note_ = nullptr;
};

// ============================================================================
// ArtworkDetailCard: Wide full-view artwork + FA/TZIP-21 metadata + controls
// ============================================================================
class ArtworkDetailCard : public tessera::Card {
 public:
  explicit ArtworkDetailCard(TezzeraPlugin *plugin) : plugin_(plugin) {}

  ~ArtworkDetailCard() override { plugin_->unsubscribe_profiles(this); }

  void open(const tessera::CardContext &c) override {
    width_ = c.width;
    height_ = c.height;
    has_pictures_ = ui::pictures();
    plugin_->subscribe_profiles(this, &ArtworkDetailCard::route_profile);

    const int pad = ui::px(10);
    const bool landscape = has_pictures_ && width_ >= height_ * 5 / 4;
    const int btn_h = std::max(ui::mm(8), ui::px(36));
    const int gap = ui::px(8);

    int meta_x = pad;
    int meta_y = pad;
    int meta_w = std::max(1, width_ - pad * 2);

    if (has_pictures_) {
      if (landscape) {
        pic_w_ = std::max(1, (width_ - pad * 3) * 56 / 100);
        pic_h_ = std::max(1, height_ - pad * 2);
        place_ = ui::picture(c.parent, tessera::Placeholder::BLOCK);
        lv_obj_set_size(place_, pic_w_, pic_h_);
        lv_obj_set_pos(place_, pad, pad);
        meta_x = pad * 2 + pic_w_;
        meta_w = std::max(1, width_ - meta_x - pad);
      } else {
        pic_w_ = std::max(1, width_ - pad * 2);
        pic_h_ = std::max(1, (height_ - pad * 3 - btn_h) * 52 / 100);
        place_ = ui::picture(c.parent, tessera::Placeholder::BLOCK);
        lv_obj_set_size(place_, pic_w_, pic_h_);
        lv_obj_set_pos(place_, pad, pad);
        meta_y = pad * 2 + pic_h_;
      }
    }

    const int th = ui::line_height(Font::TITLE);
    const int bh = ui::line_height(Font::BODY);

    int y = meta_y;
    title_ = ui::label(c.parent, Font::TITLE, theme::INK);
    lv_obj_set_width(title_, meta_w);
    lv_obj_set_pos(title_, meta_x, y);
    ui::marquee(title_, true);
    y += th + ui::px(4);

    artist_ = ui::label(c.parent, Font::BODY, theme::INK_SOFT);
    lv_obj_set_width(artist_, meta_w);
    lv_obj_set_pos(artist_, meta_x, y);
    y += bh + ui::px(3);

    collection_ = ui::label(c.parent, Font::BODY, theme::MUTED);
    lv_obj_set_width(collection_, meta_w);
    lv_obj_set_pos(collection_, meta_x, y);
    y += bh + ui::px(3);

    specs_ = ui::label(c.parent, Font::BODY, theme::MUTED);
    lv_obj_set_width(specs_, meta_w);
    lv_obj_set_pos(specs_, meta_x, y);
    y += bh + ui::px(3);

    if (y + bh + btn_h + pad <= height_) {
      count_ = ui::label(c.parent, Font::BODY, theme::MUTED);
      lv_obj_set_width(count_, meta_w);
      lv_obj_set_pos(count_, meta_x, y);
    }

    // Touch controls: Prev, Shuffle, Next (aligned along bottom of metadata pane).
    const int btn_y = height_ - pad - btn_h;
    const int btn_w = std::max(ui::mm(8), (meta_w - gap * 2) / 3);
    make_button(c.parent, 0, meta_x, btn_y, btn_w, btn_h, kIconChevronLeft);
    make_button(c.parent, 1, meta_x + btn_w + gap, btn_y, btn_w, btn_h, kIconShuffle);
    make_button(c.parent, 2, meta_x + (btn_w + gap) * 2, btn_y, btn_w, btn_h, kIconChevronRight);

    render();
  }

  void on_theme() override {
    if (title_) ui::set_color(title_, theme::INK);
    if (artist_) ui::set_color(artist_, theme::INK_SOFT);
    if (collection_) ui::set_color(collection_, theme::MUTED);
    if (specs_) ui::set_color(specs_, theme::MUTED);
    if (count_) ui::set_color(count_, theme::MUTED);
    for (int i = 0; i < 3; ++i) {
      if (btn_[i]) ui::set_fill(btn_[i], tessera::Tone::NORMAL, theme::KEY);
      if (btn_lbl_[i]) ui::set_color(btn_lbl_[i], theme::INK);
    }
  }

  void on_picture(lv_obj_t *place, tessera::PictureState state) override {
    if (!place || place != place_ || state == tessera::PictureState::SHOWN) return;
    auto &d = plugin_->deck();
    if (!d.valid || d.items.empty()) return;
    const Artwork &art = d.items[d.index];
    const uint8_t next_attempt = static_cast<uint8_t>(rendition_attempt_ + 1);
    const Rendition fallback = pick_rendition(art, pic_w_, pic_h_, next_attempt);
    if (fallback != Rendition::NONE) {
      rendition_attempt_ = next_attempt;
      ui::set_picture(place_, build_media_url(art, fallback), tessera::Fit::CONTAIN);
    }
  }

  void on_tap() override {
    auto &d = plugin_->deck();
    if (!d.valid || d.items.empty()) return;
    const tessera::Point pt = tessera::tap_point();
    if (pt.x < 0) return;
    const int n = static_cast<int>(d.items.size());
    for (int i = 0; i < 3; ++i) {
      if (rect_contains(bx_[i], by_[i], bw_[i], bh_[i], pt.x, pt.y)) {
        if (i == 0) {
          d.index = (d.index - 1 + n) % n;
        } else if (i == 1 && n > 1) {
          sort_list(d.items, SortMethod::RANDOM, d.rng_state);
          d.index = 0;
        } else if (i == 2) {
          d.index = (d.index + 1) % n;
        }
        if (d.on_sync && d.source) {
          d.on_sync(d.source, d.index, d.rng_state, d.items);
        }
        rendition_attempt_ = 0;
        render();
        return;
      }
    }
  }

 private:
  static void route_profile(void *owner, const char *address) {
    static_cast<ArtworkDetailCard *>(owner)->on_profile_resolved(address);
  }

  void on_profile_resolved(const char *address) {
    if (!address || !artist_) return;
    const auto &d = plugin_->deck();
    if (!d.valid || d.items.empty()) return;
    const int idx = std::max(0, std::min(d.index, static_cast<int>(d.items.size()) - 1));
    if (std::strcmp(d.items[idx].creator, address) == 0) {
      ui::set_text(artist_, std::string(plugin_->text("by_prefix")) +
                                artist_or_short(d.items[idx], plugin_));
    }
  }

  void make_button(lv_obj_t *parent, int i, int x, int y, int w, int h, uint32_t icon_cp) {
    bx_[i] = x;
    by_[i] = y;
    bw_[i] = w;
    bh_[i] = h;
    btn_[i] = ui::block(parent, theme::KEY);
    lv_obj_set_size(btn_[i], w, h);
    lv_obj_set_pos(btn_[i], x, y);
    ui::takes_taps(btn_[i]);

    btn_lbl_[i] = ui::label(btn_[i], Font::ICON_SMALL, theme::INK);
    const int lh = ui::line_height(Font::ICON_SMALL);
    lv_obj_set_width(btn_lbl_[i], w);
    lv_obj_set_style_text_align(btn_lbl_[i], LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_pos(btn_lbl_[i], 0, std::max(0, (h - lh) / 2));
    ui::set_text(btn_lbl_[i], ui::icon(icon_cp));
  }

  void render() {
    auto &d = plugin_->deck();
    if (!d.valid || d.items.empty()) {
      ui::set_text(title_, plugin_->text("empty_setup"));
      ui::set_text(artist_, "");
      ui::set_text(collection_, "");
      ui::set_text(specs_, "");
      if (count_) ui::set_text(count_, "");
      return;
    }
    const int idx = std::max(0, std::min(d.index, static_cast<int>(d.items.size()) - 1));
    d.index = idx;
    const Artwork &art = d.items[idx];
    plugin_->ensure_profile(art.creator);

    if (has_pictures_ && place_) {
      const Rendition r = pick_rendition(art, pic_w_, pic_h_, rendition_attempt_);
      ui::set_picture(place_, build_media_url(art, r), tessera::Fit::CONTAIN);
    }

    ui::set_text(title_, art.title[0] ? std::string(art.title) : plugin_->text("untitled"));
    ui::set_text(artist_, std::string(plugin_->text("by_prefix")) + artist_or_short(art, plugin_));

    std::string col = artwork_collection_text(art, plugin_->text("media_aleatory"));
    if (art.token_id[0]) {
      if (!col.empty()) col += "  ";
      col += plugin_->text("token_prefix");
      col += art.token_id;
    }
    ui::set_text(collection_, col);

    std::string spec;
    const char *std_lbl = standard_label(art.standard);
    if (std_lbl[0]) spec += std_lbl;
    const std::string kind = plugin_->text(media_badge_key(art));
    if (!kind.empty()) {
      if (!spec.empty()) spec += " | ";
      spec += kind;
    }
    const std::string dim = format_dimensions(art.width, art.height);
    if (!dim.empty()) {
      if (!spec.empty()) spec += " | ";
      spec += dim;
    }
    const std::string sz = format_file_size(art.file_size);
    if (!sz.empty()) {
      if (!spec.empty()) spec += " | ";
      spec += sz;
    }
    ui::set_text(specs_, spec);

    if (count_) {
      char buf[64];
      std::snprintf(buf, sizeof(buf), "%d / %zu", idx + 1, d.items.size());
      std::string info(buf);
      if (art.transfers > 0) {
        info += " | ";
        info += art.transfers == 1
                    ? plugin_->text("transfers_one")
                    : tessera::format(plugin_->text("transfers"), static_cast<int>(art.transfers));
      }
      ui::set_text(count_, info);
    }
  }

  TezzeraPlugin *plugin_ = nullptr;
  int width_ = 0;
  int height_ = 0;
  int pic_w_ = 0;
  int pic_h_ = 0;
  bool has_pictures_ = false;
  uint8_t rendition_attempt_ = 0;
  int bx_[3] = {};
  int by_[3] = {};
  int bw_[3] = {};
  int bh_[3] = {};

  lv_obj_t *place_ = nullptr;
  lv_obj_t *title_ = nullptr;
  lv_obj_t *artist_ = nullptr;
  lv_obj_t *collection_ = nullptr;
  lv_obj_t *specs_ = nullptr;
  lv_obj_t *count_ = nullptr;
  lv_obj_t *btn_[3] = {};
  lv_obj_t *btn_lbl_[3] = {};
};

// ============================================================================
// TezzeraArtSaver: Unified standby art frame & native digital clock face
// ============================================================================
class TezzeraArtSaver : public tessera::Saver {
 public:
  static constexpr size_t kMaxClockRowItems = 4;

  explicit TezzeraArtSaver(TezzeraPlugin *plugin) : plugin_(plugin) {}

  ~TezzeraArtSaver() override {
    plugin_->unsubscribe_profiles(this);
    plugin_->unsubscribe(this);
  }

  void show(const tessera::SaverContext &c) override {
    width_ = c.width;
    height_ = c.height;
    step_ = c.step;
    night_ = c.night;
    has_pictures_ = ui::pictures();
    max_items_ = max_deck_items(has_psram_memory());
    last_nonce_ = plugin_->advance_nonce();
    rng_state_ = mix_seed(esphome::millis() ^ 0xA5A55A5AU,
                          static_cast<uint32_t>(width_ * 17 + height_));

    const bool is_clock_face = (step_ == tessera::SaverStep::CLOCK);
    read_source_options(c.options["wallets"].as<JsonArrayConst>(), AddressKind::WALLET,
                        wallets_, invalid_source_);
    read_source_options(c.options["contracts"].as<JsonArrayConst>(), AddressKind::CONTRACT,
                        contracts_, invalid_source_);
    sort_ = parse_sort(c.options["sort"] | "random");
    interval_ = std::max(0, std::min(3600, c.options["interval"] | 90));
    filter_ = parse_media_filter(c.options["media"] | "all");
    cover_ = std::string(c.options["fit"] | (is_clock_face ? "cover" : "contain")) == "cover";
    show_caption_ = c.options["caption"] | !is_clock_face;
    show_clock_ = c.options["clock"] | true;
    show_date_ = c.options["clock_date"] | true;
    show_seconds_ = c.options["clock_seconds"] | false;
    scrim_ = parse_clock_scrim(c.options["clock_scrim"] | "medium");

    plugin_->subscribe(this, &TezzeraArtSaver::route_message);
    plugin_->subscribe_profiles(this, &TezzeraArtSaver::route_profile);

    const int pad = ui::px(12);
    const int btn_size = std::max(ui::mm(10), ui::px(44));
    const int gap = ui::px(8);

    // Layer 0: full-glass artwork behind scrim and overlays.
    if (has_pictures_) {
      place_ = ui::picture(c.parent, tessera::Placeholder::NONE);
      lv_obj_set_size(place_, width_, height_);
      lv_obj_set_pos(place_, 0, 0);
    }

    // Layer 1 + 2: scrim background + standard digital clock overlay.
    // Caption, nav buttons, and note live inside ui_root so they render crisply above the scrim.
    lv_obj_t *ui_root = c.parent;
    if (show_clock_) {
      clock_layer_ = ui::block(c.parent, theme::CAMERA_PAGE);
      lv_obj_set_size(clock_layer_, width_, height_);
      lv_obj_set_pos(clock_layer_, 0, 0);
      lv_obj_set_style_radius(clock_layer_, 0, 0);
      lv_obj_set_style_bg_opa(clock_layer_, 0, 0);
      lv_obj_remove_flag(clock_layer_, LV_OBJ_FLAG_CLICKABLE);
      lv_obj_remove_flag(clock_layer_, LV_OBJ_FLAG_SCROLLABLE);
      ui_root = clock_layer_;

      time_lbl_ = ui::label(clock_layer_, Font::HEADLINE, theme::CAMERA_INK);
      lv_obj_set_style_text_align(time_lbl_, LV_TEXT_ALIGN_LEFT, 0);
      lv_obj_add_flag(time_lbl_, LV_OBJ_FLAG_HIDDEN);

      ampm_lbl_ = ui::label(clock_layer_, Font::BODY_LARGE, theme::CAMERA_INK);
      lv_obj_set_style_text_opa(ampm_lbl_, 215, 0);
      lv_obj_set_style_text_align(ampm_lbl_, LV_TEXT_ALIGN_LEFT, 0);
      lv_obj_add_flag(ampm_lbl_, LV_OBJ_FLAG_HIDDEN);

      if (show_date_) {
        date_lbl_ = ui::label(clock_layer_, Font::HEADLINE, theme::CAMERA_INK);
        lv_obj_set_style_text_opa(date_lbl_, 215, 0);
        lv_obj_set_style_text_align(date_lbl_, LV_TEXT_ALIGN_CENTER, 0);
        lv_obj_add_flag(date_lbl_, LV_OBJ_FLAG_HIDDEN);
      }

      if (is_clock_face) {
        for (size_t i = 0; i < kMaxClockRowItems; ++i) {
          row_icon_[i] = ui::label(clock_layer_, Font::ICON_SMALL, theme::CAMERA_INK);
          lv_obj_set_style_text_opa(row_icon_[i], 215, 0);
          lv_obj_set_style_text_align(row_icon_[i], LV_TEXT_ALIGN_LEFT, 0);
          lv_obj_add_flag(row_icon_[i], LV_OBJ_FLAG_HIDDEN);

          row_text_[i] = ui::label(clock_layer_, Font::BODY, theme::CAMERA_INK);
          lv_obj_set_style_text_opa(row_text_[i], 215, 0);
          lv_obj_set_style_text_align(row_text_[i], LV_TEXT_ALIGN_LEFT, 0);
          lv_obj_add_flag(row_text_[i], LV_OBJ_FLAG_HIDDEN);

          if (i + 1 < kMaxClockRowItems) {
            row_sep_[i] = ui::label(clock_layer_, Font::BODY, theme::CAMERA_INK);
            lv_obj_set_style_text_opa(row_sep_[i], 190, 0);
            lv_obj_set_style_text_align(row_sep_[i], LV_TEXT_ALIGN_LEFT, 0);
            lv_obj_add_flag(row_sep_[i], LV_OBJ_FLAG_HIDDEN);
          }
        }
      }
    }

    if (show_caption_) {
      const int th = ui::line_height(Font::TITLE);
      const int bh = ui::line_height(Font::BODY);
      const int cap_h = th + bh + ui::px(12);
      const int cap_w = std::max(1, width_ - pad * 3 - btn_size * 2 - gap);
      cap_box_ = ui::block(ui_root, theme::CAMERA_PAGE);
      lv_obj_set_size(cap_box_, cap_w, cap_h);
      lv_obj_set_pos(cap_box_, pad, height_ - cap_h - pad);
      lv_obj_set_style_radius(cap_box_, ui::px(8), 0);

      title_ = ui::label(cap_box_, Font::TITLE, theme::CAMERA_INK);
      lv_obj_set_width(title_, std::max(1, cap_w - ui::px(16)));
      lv_obj_set_pos(title_, ui::px(8), ui::px(4));

      meta_ = ui::label(cap_box_, Font::BODY, theme::CAMERA_INK);
      lv_obj_set_width(meta_, std::max(1, cap_w - ui::px(16)));
      lv_obj_set_pos(meta_, ui::px(8), ui::px(4) + th);
      lv_obj_add_flag(cap_box_, LV_OBJ_FLAG_HIDDEN);
    }

    // Large standby touch controls (>= 10mm) that navigate without waking the screen.
    make_key(ui_root, 0, width_ - pad - btn_size * 2 - gap, height_ - pad - btn_size,
             btn_size, kIconChevronLeft);
    make_key(ui_root, 1, width_ - pad - btn_size, height_ - pad - btn_size,
             btn_size, kIconChevronRight);

    note_ = ui::text(ui_root, Font::BODY, theme::CAMERA_INK);
    const int nw = std::max(1, width_ - pad * 2);
    const int nh = show_clock_ ? ui::line_height(Font::BODY) : ui::line_height(Font::BODY) * 2;
    lv_obj_set_width(note_, nw);
    lv_obj_set_height(note_, nh);
    lv_obj_set_style_text_align(note_, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_pos(note_, pad, show_clock_ ? pad : (height_ - nh) / 2);
    lv_obj_add_flag(note_, LV_OBJ_FLAG_HIDDEN);

    render();
  }

  void on_state(JsonObjectConst data) override {
    if (step_ == tessera::SaverStep::CLOCK) {
      copy_trimmed(temperature_, sizeof(temperature_), data["temperature"] | "");
      row_count_ = 0;
      if (data["items"].is<JsonArrayConst>()) {
        for (JsonObjectConst item : data["items"].as<JsonArrayConst>()) {
          if (row_count_ >= kMaxClockRowItems) break;
          ClockRowItem &dst = row_items_[row_count_];
          dst = ClockRowItem{};
          dst.icon = item["icon"] | 0U;
          copy_trimmed(dst.text, sizeof(dst.text), item["text"] | "");
          dst.since = item["since"] | 0U;
          if (dst.icon != 0U || dst.text[0] != '\0' || dst.since != 0U) {
            ++row_count_;
          }
        }
      }
      if (!requested_once_) {
        requested_once_ = true;
        request_extra_sources();
      }
      update_clock(last_epoch_, true);
      render();
      return;
    }

    wait_ = data["wait"] | "";
    if (data["items"].is<JsonArrayConst>()) {
      if (wait_.empty()) received_wallet_feed_ = true;
      if (!received_sorted_wallet_) {
        erase_by_origin(deck_, ArtworkOrigin::WALLET_FEED);
        bool saw_any = false;
        merge_artwork_array(data["items"].as<JsonArrayConst>(), ArtworkOrigin::WALLET_FEED,
                            filter_, max_items_, deck_, saw_any);
        saw_wallet_items_ = saw_any;
        finalize_deck();
      }
    }
    if (!requested_once_) {
      requested_once_ = true;
      request_extra_sources();
    }
    render();
  }

  void on_tick(uint32_t epoch) override {
    const uint32_t now = esphome::millis();
    last_epoch_ = epoch;

    if (show_clock_ && epoch > 0) {
      update_clock(epoch, false);
    }

    const uint32_t nonce = plugin_->advance_nonce();
    if (nonce != last_nonce_) {
      last_nonce_ = nonce;
      if (deck_.size() > 1) {
        step(1);
        return;
      }
    }

    if ((!contracts_.empty() || needs_wallet_sort_fetch()) &&
        now - last_fetch_ms_ >= kRefreshMs) {
      request_extra_sources();
    }

    if (interval_ > 0 && !plugin_->paused() && deck_.size() > 1) {
      if (last_advance_ms_ == 0) last_advance_ms_ = now;
      if (now - last_advance_ms_ >= static_cast<uint32_t>(interval_) * 1000U) {
        step(1);
      }
    }
  }

  void on_picture(lv_obj_t *place, tessera::PictureState state) override {
    if (!place || place != place_ || deck_.empty()) return;
    if (state == tessera::PictureState::SHOWN) {
      img_failed_ = false;
      update_scrim();
      render_note();
      return;
    }
    const uint8_t next_attempt = static_cast<uint8_t>(rendition_attempt_ + 1);
    const Artwork &art = deck_[index_];
    const Rendition next = pick_rendition(art, width_, height_, next_attempt);
    if (next != Rendition::NONE) {
      rendition_attempt_ = next_attempt;
      ui::set_picture(place_, build_media_url(art, next),
                      cover_ ? tessera::Fit::COVER : tessera::Fit::CONTAIN);
      return;
    }
    img_failed_ = true;
    update_scrim();
    render_note();
  }

  void on_tap() override {
    if (deck_.size() < 2) return;
    const tessera::Point pt = tessera::tap_point();
    if (pt.x < 0) return;
    if (rect_contains(kx_[0], ky_[0], ks_[0], ks_[0], pt.x, pt.y)) {
      step(-1);
    } else if (rect_contains(kx_[1], ky_[1], ks_[1], ks_[1], pt.x, pt.y)) {
      step(1);
    }
  }

 private:
  static void route_message(void *owner, JsonObjectConst msg) {
    static_cast<TezzeraArtSaver *>(owner)->handle_message(msg);
  }

  static void route_profile(void *owner, const char *address) {
    static_cast<TezzeraArtSaver *>(owner)->on_profile_resolved(address);
  }

  void on_profile_resolved(const char *address) {
    if (!address || !meta_ || deck_.empty()) return;
    if (std::strcmp(deck_[index_].creator, address) == 0) {
      ui::set_text(meta_, subtitle_text(deck_[index_], plugin_));
    }
  }

  void update_scrim() {
    if (!clock_layer_) return;
    const bool has_art = has_pictures_ && !deck_.empty() && !img_failed_;
    const uint8_t opa = has_art ? clock_scrim_opacity(scrim_, night_) : 0;
    lv_obj_set_style_bg_opa(clock_layer_, opa, 0);
  }

  void hide_row_widgets() {
    for (size_t i = 0; i < kMaxClockRowItems; ++i) {
      if (row_icon_[i]) lv_obj_add_flag(row_icon_[i], LV_OBJ_FLAG_HIDDEN);
      if (row_text_[i]) lv_obj_add_flag(row_text_[i], LV_OBJ_FLAG_HIDDEN);
      if (i + 1 < kMaxClockRowItems && row_sep_[i]) {
        lv_obj_add_flag(row_sep_[i], LV_OBJ_FLAG_HIDDEN);
      }
    }
  }

  void update_clock(uint32_t epoch, bool force) {
    if (!show_clock_ || !clock_layer_ || !time_lbl_ || epoch == 0) return;
    const uint32_t bucket = show_seconds_ ? epoch : epoch / 60U;
    if (!force && bucket == last_clock_bucket_) return;
    last_clock_bucket_ = bucket;

    const std::string raw_time = tessera::clock_text(epoch);
    const tessera::LocalTime lt = tessera::local_time(epoch);
    const ClockParts parts = split_clock_text(raw_time.c_str(), lt.second, show_seconds_);
    if (!parts.digits[0]) return;

    const std::string date_str = (show_date_ && date_lbl_) ? tessera::date_text(epoch) : std::string();
    const bool large = ui::large();
    const int margin = ui::px(large ? 24 : 10);
    const int pad = ui::px(12);
    const int btn_size = std::max(ui::mm(10), ui::px(44));
    const int gap = ui::px(large ? 12 : 6);
    const int space = std::max(ui::px(large ? 8 : 5), 6);
    const bool show_nav = deck_.size() > 1;
    const int nav_left = show_nav ? (width_ - pad - btn_size * 2 - ui::px(8)) : width_;
    int bottom_bar_h = 0;
    if (show_nav) bottom_bar_h = std::max(bottom_bar_h, pad + btn_size);
    if (cap_box_ && !deck_.empty()) {
      const int cap_h = ui::line_height(Font::TITLE) + ui::line_height(Font::BODY) + ui::px(12);
      bottom_bar_h = std::max(bottom_bar_h, pad + cap_h);
    }

    // Reserve top strip if an invalid-source note is visible.
    int top_reserved = margin;
    if (note_ && !lv_obj_has_flag(note_, LV_OBJ_FLAG_HIDDEN)) {
      top_reserved = std::max(top_reserved, pad + ui::line_height(Font::BODY) + gap);
    }

    // Build and lay out bottom entity/temperature row for the native clock face.
    int row_h = 0;
    int row_y = height_ - margin;
    bool row_shown = false;
    if (step_ == tessera::SaverStep::CLOCK && row_text_[0]) {
      struct MeasuredItem {
        std::string icon_utf8;
        std::string text;
        int icon_w = 0;
        int text_w = 0;
        int total_w = 0;
      };
      MeasuredItem items[kMaxClockRowItems];
      size_t item_count = 0;
      const size_t n_items = row_count_;
      if (n_items > 0) {
        for (size_t i = 0; i < n_items && item_count < kMaxClockRowItems; ++i) {
          const ClockRowItem &src = row_items_[i];
          MeasuredItem &m = items[item_count];
          if (src.since > 0) {
            m.text = localized_relative_age(plugin_, epoch, src.since);
          } else {
            m.text = src.text;
          }
          if (src.icon > 0) {
            std::string g = ui::icon(src.icon);
            if (!g.empty() && ui::covers(g, Font::ICON_SMALL)) {
              m.icon_utf8 = g;
            }
          }
          if (!m.icon_utf8.empty() || !m.text.empty()) ++item_count;
        }
      } else if (temperature_[0]) {
        items[0].text = temperature_;
        item_count = 1;
      }

      hide_row_widgets();
      if (item_count > 0) {
        const int max_row_w = std::max(1, width_ - 2 * margin);
        const int icon_gap = std::max(ui::px(4), 4);
        const int sep_pad = std::max(ui::px(6), 6);
        const int icon_lh = ui::line_height(Font::ICON_SMALL);

        static constexpr Font kRowFonts[] = {Font::HEADLINE, Font::BODY_LARGE, Font::BODY};
        Font row_font = Font::BODY;
        std::string sep_str = "\xC2\xB7";
        int sep_w = 0;
        size_t fit_count = 0;
        int total_w = 0;

        auto measure_row = [&](Font f, size_t n, std::string &out_sep, int &out_sep_w) {
          out_sep = ui::covers("\xC2\xB7", f) ? "\xC2\xB7" : "|";
          out_sep_w = ui::text_width(out_sep, f);
          int sum = 0;
          for (size_t i = 0; i < n; ++i) {
            int iw = items[i].icon_utf8.empty() ? 0 : ui::text_width(items[i].icon_utf8, Font::ICON_SMALL);
            int tw = items[i].text.empty() ? 0 : ui::text_width(items[i].text, f);
            items[i].icon_w = iw;
            items[i].text_w = tw;
            int w = iw + tw + ((iw > 0 && tw > 0) ? icon_gap : 0);
            items[i].total_w = w;
            if (i > 0) sum += sep_pad * 2 + out_sep_w;
            sum += w;
          }
          return sum;
        };

        for (size_t fi = 0; fi < sizeof(kRowFonts) / sizeof(kRowFonts[0]); ++fi) {
          Font f = kRowFonts[fi];
          std::string s;
          int sw = 0;
          int w = measure_row(f, item_count, s, sw);
          if (w <= max_row_w) {
            row_font = f;
            sep_str = s;
            sep_w = sw;
            fit_count = item_count;
            total_w = w;
            break;
          }
        }
        if (fit_count == 0) {
          row_font = Font::BODY;
          for (size_t n = item_count; n >= 1; --n) {
            int w = measure_row(row_font, n, sep_str, sep_w);
            if (w <= max_row_w || n == 1) {
              fit_count = n;
              total_w = std::min(w, max_row_w);
              break;
            }
          }
        }

        const int text_lh = ui::line_height(row_font);
        row_h = std::max(text_lh, icon_lh);
        int x = std::max(margin, (width_ - total_w) / 2);
        const bool collides_nav = show_nav && (x + total_w + gap > nav_left);
        const bool lift_above_bar = (cap_box_ && !deck_.empty()) || collides_nav;
        row_y = lift_above_bar ? (height_ - bottom_bar_h - gap - row_h) : (height_ - margin - row_h);
        row_y = std::max(top_reserved, row_y);

        for (size_t i = 0; i < fit_count; ++i) {
          if (i > 0 && row_sep_[i - 1]) {
            const int sx = x + sep_pad;
            ui::set_font(row_sep_[i - 1], row_font);
            ui::set_text(row_sep_[i - 1], sep_str);
            lv_obj_set_width(row_sep_[i - 1], sep_w + 4);
            lv_obj_set_pos(row_sep_[i - 1], sx, row_y + (row_h - text_lh) / 2);
            lv_obj_remove_flag(row_sep_[i - 1], LV_OBJ_FLAG_HIDDEN);
            x += sep_pad * 2 + sep_w;
          }
          if (items[i].icon_w > 0 && row_icon_[i]) {
            ui::set_text(row_icon_[i], items[i].icon_utf8);
            lv_obj_set_width(row_icon_[i], items[i].icon_w + 4);
            lv_obj_set_pos(row_icon_[i], x, row_y + (row_h - icon_lh) / 2);
            lv_obj_remove_flag(row_icon_[i], LV_OBJ_FLAG_HIDDEN);
            x += items[i].icon_w + (items[i].text_w > 0 ? icon_gap : 0);
          }
          if (items[i].text_w > 0 && row_text_[i]) {
            ui::set_font(row_text_[i], row_font);
            ui::set_text(row_text_[i], items[i].text);
            const int avail = std::max(1, width_ - margin - x);
            lv_obj_set_width(row_text_[i], std::min(items[i].text_w + 4, avail));
            lv_obj_set_pos(row_text_[i], x, row_y + (row_h - text_lh) / 2);
            lv_obj_remove_flag(row_text_[i], LV_OBJ_FLAG_HIDDEN);
            x += items[i].text_w;
          }
        }
        row_shown = true;
      }
    }

    int bottom_reserved = margin;
    if (bottom_bar_h > 0) bottom_reserved = std::max(bottom_reserved, bottom_bar_h + gap);
    if (row_shown) bottom_reserved = std::max(bottom_reserved, (height_ - row_y) + gap);

    // Date font selection so localized date never clips.
    Font date_font = Font::HEADLINE;
    int date_h = 0;
    if (!date_str.empty() && date_lbl_) {
      static constexpr Font kDateFonts[] = {Font::HEADLINE, Font::BODY_LARGE, Font::BODY};
      const int max_dw = std::max(1, width_ - 2 * margin);
      date_font = Font::BODY;
      for (size_t fi = 0; fi < sizeof(kDateFonts) / sizeof(kDateFonts[0]); ++fi) {
        if (ui::text_width(date_str, kDateFonts[fi]) <= max_dw) {
          date_font = kDateFonts[fi];
          break;
        }
      }
      date_h = ui::line_height(date_font);
    }

    // AM/PM sizing (12-hour format only).
    const bool has_ampm = (parts.ampm[0] != '\0') && (ampm_lbl_ != nullptr);
    const Font ampm_font = large ? Font::BODY_LARGE : Font::BODY;
    const int ampm_w = has_ampm ? ui::text_width(parts.ampm, ampm_font) : 0;
    const int ampm_h = has_ampm ? ui::line_height(ampm_font) : 0;

    // Pick the largest covered digit font using worst-case sample width so digits stay steady.
    // Over artwork, cap at DIGITS_LARGE so wide 10-inch displays keep clean breathing room
    // around the art and tighten the date gap; on pure black fallback, allow DIGITS_PAGE.
    const std::string sample_digits = show_seconds_ ? "00:00:00" : "00:00";
    const int room_w = std::max(1, width_ - 2 * margin - (has_ampm ? space + ampm_w + 4 : 0));
    const int avail_h = std::max(1, height_ - top_reserved - bottom_reserved);
    const int max_digits_h = std::max(1, avail_h - (date_h > 0 ? gap + date_h : 0));
    const bool over_art = has_pictures_ && !deck_.empty() && !img_failed_;

    static constexpr Font kDigitFonts[] = {
        Font::DIGITS_PAGE, Font::DIGITS_LARGE, Font::DIGITS, Font::VALUE, Font::HEADLINE};
    const size_t first_digit_font = over_art ? 1 : 0;
    Font digits_font = Font::HEADLINE;
    for (size_t fi = first_digit_font; fi < sizeof(kDigitFonts) / sizeof(kDigitFonts[0]); ++fi) {
      const Font f = kDigitFonts[fi];
      if (!ui::covers(sample_digits, f) || !ui::covers(parts.digits, f)) continue;
      if (ui::text_width(sample_digits, f) <= room_w && ui::line_height(f) <= max_digits_h) {
        digits_font = f;
        break;
      }
    }
    const int digits_h = ui::line_height(digits_font);
    const int time_w = ui::text_width(parts.digits, digits_font);
    const int group_h = digits_h + (date_h > 0 ? gap + date_h : 0);
    const int group_y = top_reserved + std::max(0, (avail_h - group_h) / 2);

    const int row_total_w = time_w + (has_ampm ? space + ampm_w : 0);
    const int time_x = std::max(margin, (width_ - row_total_w) / 2);

    ui::set_font(time_lbl_, digits_font);
    ui::set_text(time_lbl_, parts.digits);
    lv_obj_set_width(time_lbl_, std::min(time_w + 4, std::max(1, width_ - time_x - margin)));
    lv_obj_set_pos(time_lbl_, time_x, group_y);
    lv_obj_remove_flag(time_lbl_, LV_OBJ_FLAG_HIDDEN);

    if (has_ampm) {
      const int ampm_x = time_x + time_w + space;
      const int ampm_y = group_y + std::max(0, digits_h - ampm_h - digits_h / 8);
      ui::set_font(ampm_lbl_, ampm_font);
      ui::set_text(ampm_lbl_, parts.ampm);
      lv_obj_set_width(ampm_lbl_, std::min(ampm_w + 4, std::max(1, width_ - ampm_x - margin)));
      lv_obj_set_pos(ampm_lbl_, ampm_x, ampm_y);
      lv_obj_remove_flag(ampm_lbl_, LV_OBJ_FLAG_HIDDEN);
    } else if (ampm_lbl_) {
      lv_obj_add_flag(ampm_lbl_, LV_OBJ_FLAG_HIDDEN);
    }

    if (date_lbl_) {
      if (!date_str.empty()) {
        ui::set_font(date_lbl_, date_font);
        ui::set_text(date_lbl_, date_str);
        lv_obj_set_width(date_lbl_, std::max(1, width_ - 2 * margin));
        lv_obj_set_pos(date_lbl_, margin, group_y + digits_h + gap);
        lv_obj_remove_flag(date_lbl_, LV_OBJ_FLAG_HIDDEN);
      } else {
        lv_obj_add_flag(date_lbl_, LV_OBJ_FLAG_HIDDEN);
      }
    }
  }

  void make_key(lv_obj_t *parent, int i, int x, int y, int size, uint32_t icon_cp) {
    kx_[i] = x;
    ky_[i] = y;
    ks_[i] = size;
    key_[i] = ui::block(parent, theme::CARD);
    lv_obj_set_size(key_[i], size, size);
    lv_obj_set_pos(key_[i], x, y);
    lv_obj_set_style_radius(key_[i], size / 2, 0);
    ui::takes_taps(key_[i]);

    lv_obj_t *lbl = ui::label(key_[i], Font::ICON_SMALL, theme::INK);
    lv_obj_set_width(lbl, size);
    lv_obj_set_style_text_align(lbl, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_pos(lbl, 0, std::max(0, (size - ui::line_height(Font::ICON_SMALL)) / 2));
    ui::set_text(lbl, ui::icon(icon_cp));
  }

  bool needs_wallet_sort_fetch() const {
    if (wallets_.empty()) return false;
    if (step_ == tessera::SaverStep::CLOCK) return true;
    return sort_ == SortMethod::OLDEST || sort_ == SortMethod::POPULAR;
  }

  void request_extra_sources() {
    last_fetch_ms_ = esphome::millis();
    ++fetch_gen_;
    tags_.clear();
    for (size_t i = 0; i < contracts_.size(); ++i) {
      const uint32_t re = send_contract_fetch(plugin_, contracts_[i].value, sort_);
      if (re) {
        PendingTag tag;
        tag.req_id = re;
        tag.gen = fetch_gen_;
        tag.is_contract = true;
        tags_.push_back(tag);
        plugin_->track_request(this, re);
      }
    }
    if (needs_wallet_sort_fetch()) {
      for (size_t i = 0; i < wallets_.size(); ++i) {
        const uint32_t re = send_wallet_fetch(plugin_, wallets_[i].value, sort_);
        if (re) {
          PendingTag tag;
          tag.req_id = re;
          tag.gen = fetch_gen_;
          tag.is_contract = false;
          tags_.push_back(tag);
          plugin_->track_request(this, re);
        }
      }
    }
  }

  void handle_message(JsonObjectConst msg) {
    const uint32_t re = msg["re"] | 0U;
    int found = -1;
    for (size_t i = 0; i < tags_.size(); ++i) {
      if (tags_[i].req_id == re) {
        found = static_cast<int>(i);
        break;
      }
    }
    if (found < 0 || tags_[found].gen != fetch_gen_) return;
    if ((msg["ok"] | false) && msg["result"]["items"].is<JsonArrayConst>()) {
      bool saw_any = false;
      if (tags_[found].is_contract) {
        if (contract_gen_ != fetch_gen_) {
          erase_by_origin(deck_, ArtworkOrigin::CONTRACT);
          contract_gen_ = fetch_gen_;
          saw_contract_items_ = false;
        }
        merge_artwork_array(msg["result"]["items"].as<JsonArrayConst>(), ArtworkOrigin::CONTRACT,
                            filter_, max_items_, deck_, saw_any);
        if (saw_any) saw_contract_items_ = true;
        received_contract_ = true;
      } else {
        if (sorted_wallet_gen_ != fetch_gen_) {
          erase_by_origin(deck_, ArtworkOrigin::WALLET_FEED);
          erase_by_origin(deck_, ArtworkOrigin::SORTED_WALLET);
          sorted_wallet_gen_ = fetch_gen_;
          saw_sorted_wallet_items_ = false;
        }
        merge_artwork_array(msg["result"]["items"].as<JsonArrayConst>(),
                            ArtworkOrigin::SORTED_WALLET, filter_, max_items_, deck_, saw_any);
        if (saw_any) saw_sorted_wallet_items_ = true;
        received_sorted_wallet_ = true;
      }
      extra_responded_ = true;
      finalize_deck();
      render();
    } else if (!extra_responded_) {
      extra_failed_ = true;
      render();
    }
  }

  void finalize_deck() {
    sort_list(deck_, sort_, rng_state_);
    if (index_ >= static_cast<int>(deck_.size())) index_ = 0;
    rendition_attempt_ = 0;
    img_failed_ = false;
  }

  void step(int delta) {
    if (deck_.empty()) return;
    const int n = static_cast<int>(deck_.size());
    int next = ((index_ + delta) % n + n) % n;
    if (sort_ == SortMethod::RANDOM && delta > 0 && next == 0 && n > 2) {
      sort_list(deck_, SortMethod::RANDOM, rng_state_);
    }
    index_ = next;
    last_advance_ms_ = esphome::millis();
    rendition_attempt_ = 0;
    img_failed_ = false;
    render();
  }

  void render_note() {
    if (!note_) return;
    const bool has_valid = !wallets_.empty() || !contracts_.empty();
    const bool has_any_data =
        (received_sorted_wallet_ ? saw_sorted_wallet_items_ : saw_wallet_items_) ||
        saw_contract_items_ || !deck_.empty();
    const bool received_response =
        (step_ == tessera::SaverStep::CLOCK)
            ? (received_sorted_wallet_ || received_contract_)
            : (wallets_.empty()
                   ? received_contract_
                   : (received_sorted_wallet_ || received_wallet_feed_ || received_contract_));
    const char *effective_wait = wait_.c_str();
    if (wallets_.empty()) {
      effective_wait = (extra_failed_ && !received_contract_) ? "failed" : "";
    } else if (extra_failed_ && !saw_wallet_items_ && !saw_sorted_wallet_items_) {
      effective_wait = "failed";
    }

    if (show_clock_) {
      if (step_ == tessera::SaverStep::CLOCK) {
        if (invalid_source_ && !has_valid) {
          ui::set_text(note_, plugin_->text("invalid_source"));
          lv_obj_remove_flag(note_, LV_OBJ_FLAG_HIDDEN);
        } else {
          lv_obj_add_flag(note_, LV_OBJ_FLAG_HIDDEN);
        }
        return;
      }
      if (!has_valid || deck_.empty()) {
        const std::string msg = status_line(plugin_, has_valid, invalid_source_, effective_wait,
                                            received_response, has_any_data, deck_.size(),
                                            img_failed_);
        if (!msg.empty()) {
          ui::set_text(note_, msg);
          lv_obj_remove_flag(note_, LV_OBJ_FLAG_HIDDEN);
        } else {
          lv_obj_add_flag(note_, LV_OBJ_FLAG_HIDDEN);
        }
      } else {
        lv_obj_add_flag(note_, LV_OBJ_FLAG_HIDDEN);
      }
      return;
    }

    const std::string msg = status_line(plugin_, has_valid, invalid_source_, effective_wait,
                                        received_response, has_any_data, deck_.size(), img_failed_);
    if (!msg.empty()) {
      ui::set_text(note_, msg);
      lv_obj_remove_flag(note_, LV_OBJ_FLAG_HIDDEN);
    } else {
      lv_obj_add_flag(note_, LV_OBJ_FLAG_HIDDEN);
    }
  }

  void render() {
    const bool show_nav = deck_.size() > 1;
    const bool nav_changed = (show_nav != last_show_nav_);
    const bool empty_changed = (deck_.empty() != last_deck_empty_);
    last_show_nav_ = show_nav;
    last_deck_empty_ = deck_.empty();

    for (int i = 0; i < 2; ++i) {
      if (key_[i]) {
        if (show_nav) lv_obj_remove_flag(key_[i], LV_OBJ_FLAG_HIDDEN);
        else lv_obj_add_flag(key_[i], LV_OBJ_FLAG_HIDDEN);
      }
    }

    update_scrim();

    if (deck_.empty()) {
      if (place_) ui::set_picture(place_, "", cover_ ? tessera::Fit::COVER : tessera::Fit::CONTAIN);
      if (cap_box_) lv_obj_add_flag(cap_box_, LV_OBJ_FLAG_HIDDEN);
      render_note();
      if (show_clock_ && last_epoch_ > 0 && (nav_changed || empty_changed)) {
        update_clock(last_epoch_, true);
      }
      return;
    }

    const Artwork &art = deck_[index_];
    plugin_->ensure_profile(art.creator);
    if (has_pictures_ && place_) {
      const Rendition r = pick_rendition(art, width_, height_, rendition_attempt_);
      ui::set_picture(place_, build_media_url(art, r),
                      cover_ ? tessera::Fit::COVER : tessera::Fit::CONTAIN);
    }
    if (cap_box_) {
      lv_obj_remove_flag(cap_box_, LV_OBJ_FLAG_HIDDEN);
      if (title_) ui::set_text(title_, art.title[0] ? std::string(art.title) : plugin_->text("untitled"));
      if (meta_) ui::set_text(meta_, subtitle_text(art, plugin_));
    }
    render_note();
    if (show_clock_ && last_epoch_ > 0 && (nav_changed || empty_changed)) {
      update_clock(last_epoch_, true);
    }
  }

  TezzeraPlugin *plugin_ = nullptr;
  tessera::SaverStep step_ = tessera::SaverStep::OWN;
  int width_ = 0;
  int height_ = 0;
  bool night_ = false;
  bool has_pictures_ = false;
  bool cover_ = false;
  bool show_caption_ = true;
  bool show_clock_ = true;
  bool show_date_ = true;
  bool show_seconds_ = false;
  bool invalid_source_ = false;
  bool requested_once_ = false;
  bool extra_responded_ = false;
  bool extra_failed_ = false;
  bool received_wallet_feed_ = false;
  bool received_sorted_wallet_ = false;
  bool received_contract_ = false;
  bool saw_wallet_items_ = false;
  bool saw_sorted_wallet_items_ = false;
  bool saw_contract_items_ = false;
  bool img_failed_ = false;
  bool last_show_nav_ = false;
  bool last_deck_empty_ = true;
  size_t max_items_ = kMaxDeckItemsLowRam;
  ClockScrim scrim_ = ClockScrim::MEDIUM;
  SortMethod sort_ = SortMethod::RANDOM;
  MediaFilter filter_ = MediaFilter::ALL;
  int interval_ = 90;
  int index_ = 0;
  uint8_t rendition_attempt_ = 0;
  uint32_t rng_state_ = 0xA5A55A5AU;
  uint32_t last_nonce_ = 0;
  uint32_t last_epoch_ = 0;
  uint32_t last_clock_bucket_ = 0xFFFFFFFFU;
  uint32_t last_advance_ms_ = 0;
  uint32_t last_fetch_ms_ = 0;
  uint32_t fetch_gen_ = 0;
  uint32_t contract_gen_ = 0;
  uint32_t sorted_wallet_gen_ = 0;
  char temperature_[24] = {};
  ClockRowItem row_items_[kMaxClockRowItems] = {};
  size_t row_count_ = 0;
  int kx_[2] = {};
  int ky_[2] = {};
  int ks_[2] = {};

  tessera::Text wait_;
  tessera::List<SourceAddr> wallets_;
  tessera::List<SourceAddr> contracts_;
  tessera::List<PendingTag> tags_;
  tessera::List<Artwork> deck_;

  lv_obj_t *place_ = nullptr;
  lv_obj_t *clock_layer_ = nullptr;
  lv_obj_t *time_lbl_ = nullptr;
  lv_obj_t *ampm_lbl_ = nullptr;
  lv_obj_t *date_lbl_ = nullptr;
  lv_obj_t *row_icon_[kMaxClockRowItems] = {};
  lv_obj_t *row_text_[kMaxClockRowItems] = {};
  lv_obj_t *row_sep_[kMaxClockRowItems - 1] = {};
  lv_obj_t *cap_box_ = nullptr;
  lv_obj_t *title_ = nullptr;
  lv_obj_t *meta_ = nullptr;
  lv_obj_t *note_ = nullptr;
  lv_obj_t *key_[2] = {};
};

// ============================================================================
// TezzeraPlugin
// ============================================================================
void TezzeraPlugin::setup() {
#ifdef USE_BUTTON
  if (next_button_) {
    next_button_->add_on_press_callback([this]() { this->trigger_next(); });
  }
#endif
  add_tile("art", [this]() { return new TezzeraArtTile(this); });
  add_card("artwork", [this]() { return new ArtworkDetailCard(this); }, true);
  add_saver("gallery", tessera::SaverStep::OWN, [this]() { return new TezzeraArtSaver(this); });
  add_saver("clock", tessera::SaverStep::CLOCK, [this]() { return new TezzeraArtSaver(this); });
}

bool TezzeraPlugin::paused() const {
#ifdef USE_SWITCH
  return pause_switch_ ? pause_switch_->state : false;
#else
  return false;
#endif
}

void TezzeraPlugin::set_paused(bool on) {
#ifdef USE_SWITCH
  if (!pause_switch_) return;
  if (on) pause_switch_->turn_on();
  else pause_switch_->turn_off();
#else
  (void)on;
#endif
}

void TezzeraPlugin::trigger_next() {
  ++advance_nonce_;
  tessera::refresh();
}

bool TezzeraPlugin::settings(tessera::SettingsPage &page) {
  page.icon = "\U000F03D8";
  page.toggle(
      text("setting_pause"),
      [this]() { return this->paused(); },
      [this](bool on) { this->set_paused(on); });
  page.action(
      text("setting_next"),
      ui::icon(kIconSkipNext).c_str(),
      [this]() {
#ifdef USE_BUTTON
        if (this->next_button_) {
          this->next_button_->press();
          return;
        }
#endif
        this->trigger_next();
      });
  return true;
}

void TezzeraPlugin::subscribe(void *owner, void (*on_msg)(void *owner, JsonObjectConst msg)) {
  if (!owner || !on_msg) return;
  for (size_t i = 0; i < subscribers_.size(); ++i) {
    if (subscribers_[i].owner == owner) {
      subscribers_[i].on_msg = on_msg;
      return;
    }
  }
  subscribers_.push_back({owner, on_msg});
}

void TezzeraPlugin::unsubscribe(void *owner) {
  for (size_t i = 0; i < subscribers_.size();) {
    if (subscribers_[i].owner == owner) {
      subscribers_.erase(subscribers_.begin() + static_cast<ptrdiff_t>(i));
    } else {
      ++i;
    }
  }
  for (size_t i = 0; i < pending_.size();) {
    if (pending_[i].owner == owner) {
      pending_.erase(pending_.begin() + static_cast<ptrdiff_t>(i));
    } else {
      ++i;
    }
  }
}

void TezzeraPlugin::track_request(void *owner, uint32_t req_id) {
  if (!owner || !req_id) return;
  if (pending_.size() >= 32) {
    pending_.erase(pending_.begin());
  }
  pending_.push_back({req_id, owner});
}

void TezzeraPlugin::subscribe_profiles(void *owner,
                                       void (*on_profile)(void *owner, const char *address)) {
  if (!owner || !on_profile) return;
  for (size_t i = 0; i < profile_subscribers_.size(); ++i) {
    if (profile_subscribers_[i].owner == owner) {
      profile_subscribers_[i].on_profile = on_profile;
      return;
    }
  }
  profile_subscribers_.push_back({owner, on_profile});
}

void TezzeraPlugin::unsubscribe_profiles(void *owner) {
  for (size_t i = 0; i < profile_subscribers_.size();) {
    if (profile_subscribers_[i].owner == owner) {
      profile_subscribers_.erase(profile_subscribers_.begin() + static_cast<ptrdiff_t>(i));
    } else {
      ++i;
    }
  }
}

const WalletProfile *TezzeraPlugin::find_profile(const char *address) const {
  if (!address || !address[0]) return nullptr;
  for (size_t i = 0; i < profiles_.size(); ++i) {
    if (std::strcmp(profiles_[i].address, address) == 0) {
      return &profiles_[i];
    }
  }
  return nullptr;
}

std::string TezzeraPlugin::resolve_artist_name(const Artwork &art) const {
  return format_artist_name(art, find_profile(art.creator), text("unknown_artist"));
}

void TezzeraPlugin::on_interval(uint32_t now_ms) {
  prune_stale_profile_requests(now_ms);
}

void TezzeraPlugin::prune_stale_profile_requests(uint32_t now_ms) {
  for (size_t i = 0; i < pending_profiles_.size();) {
    if (!request_timed_out(pending_profiles_[i].sent_ms, now_ms, kProfileReqTimeoutMs)) {
      ++i;
      continue;
    }
    const PendingProfileReq req = pending_profiles_[i];
    pending_profiles_.erase(pending_profiles_.begin() + static_cast<ptrdiff_t>(i));

    WalletProfile *p = nullptr;
    for (size_t j = 0; j < profiles_.size(); ++j) {
      if (std::strcmp(profiles_[j].address, req.address) == 0) {
        p = &profiles_[j];
        break;
      }
    }
    if (!p) continue;
    p->updated_ms = now_ms == 0 ? 1U : now_ms;
    if (!req.is_alias) {
      p->domain_pending = false;
      p->domain_done = true;
    } else {
      p->alias_pending = false;
      p->alias_done = true;
    }
  }
}

void TezzeraPlugin::ensure_profile(const char *address) {
  if (classify_address(address) != AddressKind::WALLET) return;
  const uint32_t now = esphome::millis();
  prune_stale_profile_requests(now);

  int idx = -1;
  for (size_t i = 0; i < profiles_.size(); ++i) {
    if (std::strcmp(profiles_[i].address, address) == 0) {
      idx = static_cast<int>(i);
      break;
    }
  }

  if (idx >= 0) {
    WalletProfile &p = profiles_[idx];
    if (!p.domain_pending && !p.alias_pending && profile_is_stale(p, now, kProfileTtlMs)) {
      p.domain_done = false;
      p.alias_done = false;
    }
  } else {
    const size_t max_cache = max_profile_cache(has_psram_memory());
    if (profiles_.size() >= max_cache) {
      int evict = -1;
      uint32_t oldest_age = 0;
      for (size_t i = 0; i < profiles_.size(); ++i) {
        if (profiles_[i].domain_pending || profiles_[i].alias_pending) continue;
        const uint32_t age = static_cast<uint32_t>(now - profiles_[i].updated_ms);
        if (evict < 0 || age > oldest_age) {
          evict = static_cast<int>(i);
          oldest_age = age;
        }
      }
      if (evict < 0) return;  // All cached entries are currently in-flight.
      profiles_.erase(profiles_.begin() + static_cast<ptrdiff_t>(evict));
    }
    WalletProfile fresh;
    copy_trimmed(fresh.address, sizeof(fresh.address), address);
    profiles_.push_back(fresh);
    idx = static_cast<int>(profiles_.size()) - 1;
  }

  WalletProfile &p = profiles_[idx];
  if (pending_profiles_.size() >= kMaxInFlightProfiles) return;

  const uint32_t sent_stamp = now == 0 ? 1U : now;
  if (!p.domain_done && !p.domain_pending) {
    const uint32_t re = send_domain_resolve(this, p.address);
    if (re) {
      PendingProfileReq req;
      req.req_id = re;
      req.sent_ms = sent_stamp;
      copy_utf8(req.address, sizeof(req.address), p.address);
      req.is_alias = false;
      pending_profiles_.push_back(req);
      p.domain_pending = true;
    }
  } else if (profile_needs_alias_fallback(p)) {
    const uint32_t re = send_alias_resolve(this, p.address);
    if (re) {
      PendingProfileReq req;
      req.req_id = re;
      req.sent_ms = sent_stamp;
      copy_utf8(req.address, sizeof(req.address), p.address);
      req.is_alias = true;
      pending_profiles_.push_back(req);
      p.alias_pending = true;
    }
  }
}

void TezzeraPlugin::on_message(JsonObjectConst message) {
  const uint32_t re = message["re"] | 0U;
  if (!re) return;

  // Check wallet-to-profile resolution replies first (shared across all tiles/cards/savers).
  for (size_t i = 0; i < pending_profiles_.size(); ++i) {
    if (pending_profiles_[i].req_id == re) {
      const PendingProfileReq req = pending_profiles_[i];
      pending_profiles_.erase(pending_profiles_.begin() + static_cast<ptrdiff_t>(i));

      WalletProfile *p = nullptr;
      for (size_t j = 0; j < profiles_.size(); ++j) {
        if (std::strcmp(profiles_[j].address, req.address) == 0) {
          p = &profiles_[j];
          break;
        }
      }
      if (!p) return;

      const uint32_t now = esphome::millis();
      p->updated_ms = now == 0 ? 1U : now;
      const bool ok = message["ok"] | false;

      if (!req.is_alias) {
        p->domain_pending = false;
        p->domain_done = true;
        if (ok && message["result"].is<JsonObjectConst>()) {
          JsonObjectConst res = message["result"].as<JsonObjectConst>();
          normalize_profile_name(p->primary_domain, sizeof(p->primary_domain),
                                 res["p"] | "", p->address);
          normalize_profile_name(p->hack_domain, sizeof(p->hack_domain),
                                 res["h"] | "", p->address);
        }
        if (!resolve_profile_display_name(*p).empty()) {
          for (size_t s = 0; s < profile_subscribers_.size(); ++s) {
            if (profile_subscribers_[s].owner && profile_subscribers_[s].on_profile) {
              profile_subscribers_[s].on_profile(profile_subscribers_[s].owner, p->address);
            }
          }
        } else {
          // Stage 2 waterfall: fall back to TzKT ecosystem account alias.
          ensure_profile(p->address);
        }
      } else {
        p->alias_pending = false;
        p->alias_done = true;
        if (ok && message["result"].is<JsonObjectConst>()) {
          JsonObjectConst res = message["result"].as<JsonObjectConst>();
          normalize_profile_name(p->tzkt_alias, sizeof(p->tzkt_alias),
                                 res["al"] | "", p->address);
        }
        if (!resolve_profile_display_name(*p).empty()) {
          for (size_t s = 0; s < profile_subscribers_.size(); ++s) {
            if (profile_subscribers_[s].owner && profile_subscribers_[s].on_profile) {
              profile_subscribers_[s].on_profile(profile_subscribers_[s].owner, p->address);
            }
          }
        }
      }
      return;
    }
  }

  void *owner = nullptr;
  for (size_t i = 0; i < pending_.size(); ++i) {
    if (pending_[i].req_id == re) {
      owner = pending_[i].owner;
      pending_.erase(pending_.begin() + static_cast<ptrdiff_t>(i));
      break;
    }
  }
  if (!owner) return;
  for (size_t i = 0; i < subscribers_.size(); ++i) {
    if (subscribers_[i].owner == owner && subscribers_[i].on_msg) {
      subscribers_[i].on_msg(owner, message);
      return;
    }
  }
}

void TezzeraPlugin::set_deck(void *source, const tessera::List<Artwork> &items, int index,
                             SortMethod sort, uint32_t rng_state, bool cover,
                             void (*on_sync)(void *source, int index, uint32_t rng_state,
                                             const tessera::List<Artwork> &items)) {
  deck_.source = source;
  deck_.on_sync = on_sync;
  deck_.items.clear();
  for (size_t i = 0; i < items.size(); ++i) deck_.items.push_back(items[i]);
  deck_.index = index;
  deck_.sort = sort;
  deck_.rng_state = rng_state;
  deck_.cover = cover;
  deck_.valid = !deck_.items.empty();
}

void TezzeraPlugin::detach_deck_source(void *source) {
  if (deck_.source == source) {
    deck_.source = nullptr;
    deck_.on_sync = nullptr;
  }
}

}  // namespace esphome::tezzera
