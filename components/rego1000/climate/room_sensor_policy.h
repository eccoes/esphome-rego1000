#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>

namespace rego {
struct RoomSampleConfig {
  uint32_t timeout_ms{180000};
  uint32_t recovery_ms{120000};
  uint16_t recovery_samples{5};
  float min_temp{5.0f};
  float max_temp{35.0f};
  float max_rate_per_min{2.0f};
};

inline float room_nan() { return std::numeric_limits<float>::quiet_NaN(); }

// Time is measured using monotonic unsigned millis; wraparound is intentional.
// A new identical measurement is valid; no cached-value heartbeat is generated.
class RoomSample {
 public:
  void ingest(float value, uint32_t now, const RoomSampleConfig &cfg) {
    if (count_ && uint32_t(now - last_good_) >= cfg.timeout_ms)
      count_ = 0;
    seen_ = true;
    last_seen_ = now;
    if (!std::isfinite(value) || value < cfg.min_temp || value > cfg.max_temp) {
      count_ = 0;
      return;
    }
    if (count_ && cfg.max_rate_per_min > 0) {
      const float allowed = std::max(0.5f, cfg.max_rate_per_min *
                                       float(uint32_t(now - last_good_)) / 60000.0f);
      if (std::fabs(value - value_) > allowed) {
        count_ = 0;
        return;
      }
    }
    if (!count_) first_good_ = now;
    if (count_ < UINT16_MAX) ++count_;
    value_ = value;
    last_good_ = now;
  }

  bool usable(uint32_t now, const RoomSampleConfig &cfg) const {
    return count_ >= cfg.recovery_samples &&
           uint32_t(now - last_good_) < cfg.timeout_ms &&
           uint32_t(now - first_good_) >= cfg.recovery_ms;
  }

  float age_seconds(uint32_t now) const {
    return seen_ ? float(uint32_t(now - last_seen_)) / 1000.0f : room_nan();
  }
  float value() const { return value_; }

 private:
  bool seen_{false};
  uint16_t count_{0};
  uint32_t last_seen_{0}, last_good_{0}, first_good_{0};
  float value_{room_nan()};
};

inline unsigned room_source_mask(const RoomSample &primary, const RoomSample &backup,
                                 uint32_t now, const RoomSampleConfig &cfg) {
  return (primary.usable(now, cfg) ? 1u : 0u) |
         (backup.usable(now, cfg) ? 2u : 0u);
}

inline float room_effective(const RoomSample &primary, const RoomSample &backup,
                            unsigned mask, bool use_average) {
  if (mask == 3) return use_average ? (primary.value() + backup.value()) / 2.0f
                                    : primary.value();
  if (mask == 1) return primary.value();
  if (mask == 2) return backup.value();
  return room_nan();
}

// Only a confirmed automatic disable grants permission to re-enable. A false
// register at boot or a manual disable during healthy operation stays false.
// Retry boundedly; never turn a stale/unknown readback into a confirmed value.
class RoomAckPolicy {
 public:
  void tick(uint32_t now, bool known, bool active, uint32_t sequence,
            bool fault, bool ready) {
    if (pending_) {
      if (known && sequence != sent_sequence_ && active == pending_target_) {
        auto_disabled_ = !pending_target_;
        pending_ = false;
        attempts_ = 0;
        wanted_ = -1;
      } else if (uint32_t(now - last_attempt_) < 20000) {
        request_ = -1;
        return;
      } else {
        pending_ = false;
      }
    }
    request_ = -1;
    if (!known) return;
    if (active && !fault && ready) auto_disabled_ = false;
    const int wanted = fault && active ? 0 :
                       (!fault && ready && !active && auto_disabled_ ? 1 : -1);
    if (wanted != wanted_) {
      wanted_ = wanted;
      attempts_ = 0;
    }
    if (wanted < 0 || attempts_ >= 3) return;
    if (attempts_ && uint32_t(now - last_attempt_) < 30000) return;
    request_ = wanted;
  }

  int request() const { return request_; }
  void attempted(uint32_t now, uint32_t sequence, bool sent) {
    if (request_ < 0) return;
    ++attempts_;
    last_attempt_ = now;
    sent_sequence_ = sequence;
    pending_target_ = request_ != 0;
    pending_ = sent;
    request_ = -1;
  }

  bool auto_disabled() const { return auto_disabled_; }
  bool retry_exhausted() const { return wanted_ >= 0 && attempts_ >= 3 && !pending_; }

 private:
  int wanted_{-1}, request_{-1};
  uint8_t attempts_{0};
  bool auto_disabled_{false}, pending_{false}, pending_target_{false};
  uint32_t last_attempt_{0}, sent_sequence_{0};
};
}  // namespace rego
