#pragma once
#include "esphome.h"
#include "esphome/components/rego1000/rego.h"
#include <cmath>
#include "room_sensor_policy.h"

#define INDOOR_THERMOSTAT_TEMP_CAN_ID 0x10000060
#define INDOOR_THERMOSTAT_DIAL_CAN_ID 0x10004060
#define INDOOR_THERMOSTAT_DIAL_MIDPOINT 0x200

using namespace esphome;
using namespace esphome::climate;

namespace rego {

// Dedicated polling instance for GT5_KVITTERAD; never optimistic.
class RegoRoomAck : public RegoBase {
 public:
  void data_recv(const std::vector<uint8_t>& data, uint32_t can_id) override {
    if (data.size() != 1 && data.size() != 2 && data.size() != 4) return;
    const int value = this->parse_data(data);
    if (value != 0 && value != 1) return;
    this->inferred_data_len = data.size();
    this->publish(float(value));
  }

  void publish(float value) override {
    if (value != 0.0f && value != 1.0f) return;
    active_ = value == 1.0f;
    seen_ = true;
    last_seen_ = millis();
    ++sequence_;
  }

  bool known(uint32_t now) const {
    return seen_ && uint32_t(now - last_seen_) < 30000;
  }
  bool active() const { return active_; }
  uint32_t sequence() const { return sequence_; }

  bool request(bool active) {
    if (!known(millis())) return false;
    if (!this->send_data(this->can_poll_id, active ? 1 : 0)) return false;
    this->schedule_readback();
    return true;
  }

 private:
  bool active_{false}, seen_{false};
  uint32_t last_seen_{0}, sequence_{0};
};

class RegoClimate : public Climate, public RegoBase {
public:
  RegoClimate() {
    this->preset = CLIMATE_PRESET_HOME;
    this->mode = CLIMATE_MODE_HEAT;
    this->action = CLIMATE_ACTION_HEATING;
  }

  void setup() override {
    RegoBase::setup();
    // Poll the setpoint right after boot. The indoor temperature cannot be sent
    // until a first reply has been received (it determines the data length), and
    // with a long poll_interval the pump would otherwise raise a room sensor alarm.
    this->set_timeout(SCHED_ID_INITIAL_POLL, 1000, [this]() { this->rego_poll(); });
    if (this->indoor_sensor != nullptr) {
      if (backup_sensor_ != nullptr) {
        boot_time_ = millis();
        this->indoor_sensor->add_on_raw_state_callback([this](float value) {
          samples_[0].ingest(value, millis(), room_config_);
        });
        backup_sensor_->add_on_raw_state_callback([this](float value) {
          samples_[1].ingest(value, millis(), room_config_);
        });
      }
      this->set_interval(SCHED_ID_INDOOR_TEMP, 5000, [this]() { this->update_indoor_temperature(); });
    }
  }

  ClimateTraits traits() override {
    auto traits = climate::ClimateTraits();
    traits.add_feature_flags(climate::CLIMATE_SUPPORTS_CURRENT_TEMPERATURE);
    traits.set_supported_modes({climate::CLIMATE_MODE_HEAT});
    traits.set_visual_min_temperature(12.0);
    traits.set_visual_max_temperature(25.0);
    traits.set_visual_temperature_step(0.1);
    return traits;
  }

  virtual void publish(float value) override {
    float target = value / 10.0f;
    if (std::isnan(this->target_temperature) || std::fabs(this->target_temperature - target) >= 0.05f) {
      this->target_temperature = target;
      this->publish_state();
    }
  }

  void set_indoor_sensor(sensor::Sensor *indoor_sensor) {
    this->indoor_sensor = indoor_sensor;
  }

  void set_redundant_room(sensor::Sensor *backup, RegoRoomAck *ack, bool writes,
                         bool average, uint32_t timeout_ms, uint32_t recovery_ms,
                         uint16_t recovery_samples, float min_temp, float max_temp, float max_rate) {
    backup_sensor_ = backup;
    room_ack_ = ack;
    room_writes_ = writes;
    room_average_ = average;
    room_config_ = {timeout_ms, recovery_ms, recovery_samples, min_temp, max_temp, max_rate};
  }

  unsigned room_mask() const {
    return room_source_mask(samples_[0], samples_[1], millis(), room_config_);
  }
  float room_temperature() const {
    return room_effective(samples_[0], samples_[1], room_mask(), room_average_);
  }
  float room_age(unsigned source) const { return samples_[source].age_seconds(millis()); }
  float room_difference() const {
    return room_mask() == 3 ? std::fabs(samples_[0].value() - samples_[1].value()) : room_nan();
  }
  float room_ack_state() const {
    return room_ack_ && room_ack_->known(millis()) ? (room_ack_->active() ? 1.0f : 0.0f) : room_nan();
  }
  bool room_auto_disabled() const { return ack_policy_.auto_disabled(); }
  bool room_retry_exhausted() const { return ack_policy_.retry_exhausted(); }
  bool room_tx_ok() const {
    return tx_seen_ && uint32_t(millis() - last_tx_) < 30000 && room_mask() != 0;
  }
  bool room_writes_enabled() const { return room_writes_; }

  void update_redundant_room() {
    const uint32_t now = millis();
    const float temp = room_temperature();
    const bool valid = std::isfinite(temp);
    if ((valid && (!std::isfinite(this->current_temperature) ||
                   std::fabs(this->current_temperature - temp) >= 0.05f)) ||
        (!valid && std::isfinite(this->current_temperature))) {
      this->current_temperature = valid ? temp : room_nan();
      this->publish_state();
    }
    if (!room_writes_) return;  // Observe only, including no emulator frames.
    bool sent = false;
    // Existing emulation uses the setpoint reply's inferred payload length.
    // For the new Bosch path refuse any unexpected width instead of guessing.
    if (valid && this->inferred_data_len == 2) {
      const bool dial_ok = this->send_data(INDOOR_THERMOSTAT_DIAL_CAN_ID, INDOOR_THERMOSTAT_DIAL_MIDPOINT);
      const bool temp_ok = this->send_data(INDOOR_THERMOSTAT_TEMP_CAN_ID, std::lround(temp * 10.0f));
      sent = dial_ok && temp_ok;
      if (sent) {
        last_tx_ = now;
        tx_seen_ = true;
      }
    }
    // Never retransmit an old temperature on total sensor loss.
    const bool tx_stale = uint32_t(now - (tx_seen_ ? last_tx_ : boot_time_)) >= 30000;
    const bool fault = !valid || tx_stale;
    ack_policy_.tick(now, room_ack_->known(now), room_ack_->active(), room_ack_->sequence(),
                     fault, valid && sent);
    const int request = ack_policy_.request();
    if (request >= 0) {
      ESP_LOGI(TAG, "Room sensor: requesting GT5 acknowledgement %d", request);
      const uint32_t seq = room_ack_->sequence();
      ack_policy_.attempted(now, seq, room_ack_->request(request != 0));
    }
  }

  void update_indoor_temperature() {
    if (backup_sensor_ != nullptr) {
      this->update_redundant_room();
      return;
    }
    if (this->indoor_sensor == nullptr || !this->indoor_sensor->has_state())
      return;

    float temp = this->indoor_sensor->state;

    // NaN (Home Assistant entity "unavailable" or a timeout in YAML): send nothing.
    // The pump raises its room sensor alarm and falls back to the heating curve.
    if (std::isnan(temp))
      return;

    // Publish to Home Assistant only when the value has changed
    if (std::isnan(this->current_temperature) || std::fabs(this->current_temperature - temp) >= 0.05f) {
      this->current_temperature = temp;
      this->publish_state();
    }

    // Always send to the pump, every 5 seconds
    int32_t indoor_temp = std::lround(temp * 10.0f);
    this->send_data(INDOOR_THERMOSTAT_DIAL_CAN_ID, INDOOR_THERMOSTAT_DIAL_MIDPOINT);
    this->send_data(INDOOR_THERMOSTAT_TEMP_CAN_ID, indoor_temp);
  }

  void control(const ClimateCall &call) override {
    // The optional Bosch package defaults to read-only diagnostics.
    if (backup_sensor_ != nullptr && !room_writes_) return;
    if (!call.get_target_temperature().has_value())
      return;

    float requested = *call.get_target_temperature();
    int32_t indoor_setpoint = std::lround(requested * 10.0f);
    if (this->send_data(this->can_poll_id, indoor_setpoint)) {
      this->target_temperature = requested;
      this->schedule_readback();
    } else {
      ESP_LOGW(TAG, "Setpoint write not sent, keeping current target");
    }
    // Publish in both cases so Home Assistant shows the current setpoint
    this->publish_state();
  }

protected:
  sensor::Sensor *indoor_sensor{nullptr};
  sensor::Sensor *backup_sensor_{nullptr};
  RegoRoomAck *room_ack_{nullptr};
  RoomSampleConfig room_config_{};
  RoomSample samples_[2];
  RoomAckPolicy ack_policy_;
  bool room_writes_{false}, room_average_{true}, tx_seen_{false};
  uint32_t boot_time_{0}, last_tx_{0};
};

}  // namespace rego
