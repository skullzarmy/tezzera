#pragma once

#include <cstdint>
#include <functional>

#include "esphome/core/component.h"
#include "esphome/components/smart_display/plugin_api.h"
#include "tezzera_model.h"

#ifdef USE_SWITCH
#include "esphome/components/switch/switch.h"
#endif
#ifdef USE_BUTTON
#include "esphome/components/button/button.h"
#endif

namespace esphome::tezzera {

struct FetchSubscriber {
  void *owner = nullptr;
  void (*on_msg)(void *owner, JsonObjectConst msg) = nullptr;
};

struct ProfileSubscriber {
  void *owner = nullptr;
  void (*on_profile)(void *owner, const char *address) = nullptr;
};

struct PendingProfileReq {
  uint32_t req_id = 0;
  uint32_t sent_ms = 0;
  char address[40] = {};
  bool is_alias = false;
};

struct ActiveDeck {
  tessera::List<Artwork> items;
  int index = 0;
  uint32_t rng_state = 0x51A7C0DEU;
  SortMethod sort = SortMethod::NEWEST;
  bool cover = false;
  bool valid = false;
  void *source = nullptr;
  void (*on_sync)(void *source, int index, uint32_t rng_state, const tessera::List<Artwork> &items) = nullptr;
};

class TezzeraPlugin : public Component, public tessera::Plugin {
 public:
  void setup() override;
  float get_setup_priority() const override { return setup_priority::DATA; }
  void on_interval(uint32_t now_ms) override;
  bool settings(tessera::SettingsPage &page) override;
  void on_message(JsonObjectConst message) override;

#ifdef USE_SWITCH
  void set_pause_switch(switch_::Switch *sw) { pause_switch_ = sw; }
#endif
#ifdef USE_BUTTON
  void set_next_button(button::Button *btn) { next_button_ = btn; }
#endif

  bool paused() const;
  void set_paused(bool on);
  uint32_t advance_nonce() const { return advance_nonce_; }
  void trigger_next();

  // Subscriber registry so tiles/savers safely receive routed asked-fetch replies.
  void subscribe(void *owner, void (*on_msg)(void *owner, JsonObjectConst msg));
  void unsubscribe(void *owner);
  void track_request(void *owner, uint32_t req_id);

  // Shared wallet-to-profile cache (hack.tez resolve -> TzKT alias fallback).
  void subscribe_profiles(void *owner, void (*on_profile)(void *owner, const char *address));
  void unsubscribe_profiles(void *owner);
  const WalletProfile *find_profile(const char *address) const;
  std::string resolve_artist_name(const Artwork &art) const;
  void ensure_profile(const char *address);
  void prune_stale_profile_requests(uint32_t now_ms);

  // Shared active deck for ArtworkDetailCard (open from a tile or standalone).
  ActiveDeck &deck() { return deck_; }
  const ActiveDeck &deck() const { return deck_; }
  void set_deck(void *source, const tessera::List<Artwork> &items, int index, SortMethod sort,
                uint32_t rng_state, bool cover,
                void (*on_sync)(void *source, int index, uint32_t rng_state,
                                const tessera::List<Artwork> &items));
  void detach_deck_source(void *source);

 private:
  struct PendingRequest {
    uint32_t req_id = 0;
    void *owner = nullptr;
  };

#ifdef USE_SWITCH
  switch_::Switch *pause_switch_ = nullptr;
#endif
#ifdef USE_BUTTON
  button::Button *next_button_ = nullptr;
#endif
  uint32_t advance_nonce_ = 0;
  tessera::List<FetchSubscriber> subscribers_;
  tessera::List<PendingRequest> pending_;
  tessera::List<WalletProfile> profiles_;
  tessera::List<ProfileSubscriber> profile_subscribers_;
  tessera::List<PendingProfileReq> pending_profiles_;
  ActiveDeck deck_;
};

}  // namespace esphome::tezzera
