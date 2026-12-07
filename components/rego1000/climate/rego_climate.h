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
    last_seen_ = esphome::millis();
    ++sequence_;
  }

  bool known(uint32_t now) const {
    return seen_ && uint32_t(now - last_seen_) < 30000;
  }
  bool active() const { return active_; }
  uint32_t sequence() const { return sequence_; }

  bool request(bool active) {
    if (!known(esphome::millis())) return false;
    if (!this->send_data(this->can_poll_id, active ? 1 : 0)) return false;
    this->schedule_readback();
    return true;
  }

 private:
  bool active_{false}, seen_{false};
  uint32_t last_seen_{0}, sequence_{0};
};

// Read-only poll of one numeric register (the active room setpoint for the
// neutral fallback). Never written.
class RegoRoomValue : public RegoBase {
 public:
  void publish(float value) override {
    if (!std::isfinite(value)) return;
    value_ = value;
    seen_ = true;
    last_seen_ = esphome::millis();
  }
  float value(uint32_t now) const {
    return seen_ && uint32_t(now - last_seen_) < 60000 ? value_ : room_nan();
  }

 private:
  float value_{room_nan()};
  bool seen_{false};
  uint32_t last_seen_{0};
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
        boot_time_ = esphome::millis();
        fault_delay_.start(boot_time_);
        this->indoor_sensor->add_on_raw_state_callback([this](float value) {
          samples_[0].ingest(value, esphome::millis(), room_config_);
        });
        backup_sensor_->add_on_raw_state_callback([this](float value) {
          samples_[1].ingest(value, esphome::millis(), room_config_);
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

  void set_redundant_room(sensor::Sensor *backup, RegoRoomAck *ack, RegoRoomValue *neutral,
                         bool writes, bool average, bool neutral_fallback, uint32_t fault_delay_ms,
                         uint32_t timeout_ms, uint32_t recovery_ms,
                         uint16_t recovery_samples, float min_temp, float max_temp, float max_rate) {
    backup_sensor_ = backup;
    room_ack_ = ack;
    room_neutral_reader_ = neutral;
    room_writes_ = writes;
    room_average_ = average;
    room_neutral_fallback_ = neutral_fallback;
    room_fault_delay_ms_ = fault_delay_ms;
    room_config_ = {timeout_ms, recovery_ms, recovery_samples, min_temp, max_temp, max_rate};
  }

  unsigned room_mask() const {
    return room_source_mask(samples_[0], samples_[1], esphome::millis(), room_config_);
  }
  float room_temperature() const {
    return room_effective(samples_[0], samples_[1], room_mask(), room_average_);
  }
  float room_age(unsigned source) const { return samples_[source].age_seconds(esphome::millis()); }
  float room_difference() const {
    return room_mask() == 3 ? std::fabs(samples_[0].value() - samples_[1].value()) : room_nan();
  }
  float room_ack_state() const {
    return room_ack_ && room_ack_->known(esphome::millis()) ? (room_ack_->active() ? 1.0f : 0.0f) : room_nan();
  }
  bool room_auto_disabled() const { return ack_policy_.auto_disabled(); }
  bool room_retry_exhausted() const { return ack_policy_.retry_exhausted(); }
  bool room_tx_ok() const {
    return tx_seen_ && uint32_t(esphome::millis() - last_tx_) < 30000 && room_mask() != 0;
  }
  bool room_writes_enabled() const { return room_writes_; }
  // Manual acknowledgement of the room sensor in the pump (GT5_KVITTERAD = 1),
  // from a button in Home Assistant. The pump only uses the room sensor once
  // it is acknowledged (on the display or here). Refused unless writes are
  // enabled and temperature frames are actually being sent, so the pump is
  // never told to use a silent room sensor.
  bool room_acknowledge() {
    if (!room_writes_ || room_ack_ == nullptr) {
      ESP_LOGW(TAG, "Room sensor acknowledge refused: writes disabled or no ack_variable");
      return false;
    }
    if (!tx_seen_ || uint32_t(esphome::millis() - last_tx_) >= 30000) {
      ESP_LOGW(TAG, "Room sensor acknowledge refused: no room temperature frames sent in the last 30 s");
      return false;
    }
    const bool ok = room_ack_->request(true);
    ESP_LOGI(TAG, "Room sensor acknowledge %s", ok ? "sent" : "not sent (acknowledgement register not read yet)");
    return ok;
  }

  // True while the neutral fallback is what is being sent to the pump.
  bool room_neutral_sending() const { return neutral_sending_; }
  float room_neutral_setpoint() const {
    return room_neutral_reader_ ? room_neutral_reader_->value(esphome::millis()) : room_nan();
  }

  void update_redundant_room() {
    const uint32_t now = esphome::millis();
    const float temp = room_temperature();
    const bool valid = std::isfinite(temp);
    if ((valid && (!std::isfinite(this->current_temperature) ||
                   std::fabs(this->current_temperature - temp) >= 0.05f)) ||
        (!valid && std::isfinite(this->current_temperature))) {
      this->current_temperature = valid ? temp : room_nan();
      this->publish_state();
    }
    if (!room_writes_) return;  // Observe only, including no emulator frames.
    const float send = room_value_to_send(temp, room_neutral_fallback_,
                                          room_neutral_setpoint(), this->target_temperature);
    bool sent = false;
    // Existing emulation uses the setpoint reply's inferred payload length.
    // For the new Bosch path refuse any unexpected width instead of guessing.
    if (std::isfinite(send) && this->inferred_data_len == 2) {
      const bool dial_ok = this->send_data(INDOOR_THERMOSTAT_DIAL_CAN_ID, INDOOR_THERMOSTAT_DIAL_MIDPOINT);
      const bool temp_ok = this->send_data(INDOOR_THERMOSTAT_TEMP_CAN_ID, std::lround(send * 10.0f));
      sent = dial_ok && temp_ok;
      if (sent) {
        last_tx_ = now;
        tx_seen_ = true;
      }
    } else if (std::isfinite(send) && uint32_t(now - last_block_log_) >= 60000) {
      last_block_log_ = now;
      ESP_LOGW(TAG, "Room temperature not sent: setpoint reply length is %u bytes (2 required)",
               (unsigned) this->inferred_data_len);
    }
    neutral_sending_ = sent && !valid;
    // Neutral fallback: no register is ever written.
    if (room_neutral_fallback_ || room_ack_ == nullptr) return;
    // Acknowledgement fallback (opt-in): never retransmit an old temperature;
    // a fault must last fault_delay before GT5 is touched, boot included.
    const bool tx_stale = uint32_t(now - (tx_seen_ ? last_tx_ : boot_time_)) >= 30000;
    const bool fault = fault_delay_.update(!valid || tx_stale, now, room_fault_delay_ms_);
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
    // The optional Bosch package defaults to read-only diagnostics. Publish the
    // unchanged target so Home Assistant does not show a setpoint never sent.
    if (backup_sensor_ != nullptr && !room_writes_) {
      ESP_LOGW(TAG, "Room setpoint write ignored: writes are disabled");
      this->publish_state();
      return;
    }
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
  RegoRoomValue *room_neutral_reader_{nullptr};
  FaultDelay fault_delay_;
  bool room_neutral_fallback_{true}, neutral_sending_{false};
  uint32_t room_fault_delay_ms_{600000}, last_block_log_{0};
  RoomSampleConfig room_config_{};
  RoomSample samples_[2];
  RoomAckPolicy ack_policy_;
  bool room_writes_{false}, room_average_{true}, tx_seen_{false};
  uint32_t boot_time_{0}, last_tx_{0};
};

}  // namespace rego
