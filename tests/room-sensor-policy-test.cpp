#include "../components/rego1000/climate/room_sensor_policy.h"
#include <cassert>
#include <cmath>
#include <iostream>

using namespace rego;
int main() {
  // Short limits, as for locally sampled sensors (defaults are for HA).
  RoomSampleConfig cfg;
  cfg.timeout_ms = 180000;
  cfg.recovery_ms = 120000;
  cfg.recovery_samples = 5;
  RoomSample primary, backup;
  assert(room_source_mask(primary, backup, 0, cfg) == 0);
  for (uint32_t t = 0; t <= 120000; t += 30000) {
    primary.ingest(21, t, cfg);
    backup.ingest(20, t, cfg);
    if (t < 120000) assert(room_source_mask(primary, backup, t, cfg) == 0);
  }
  assert(room_source_mask(primary, backup, 120000, cfg) == 3);
  assert(room_effective(primary, backup, 3, true) == 20.5f);
  assert(room_effective(primary, backup, 3, false) == 21);
  primary.ingest(100, 150000, cfg);
  assert(room_source_mask(primary, backup, 150000, cfg) == 2);
  assert(room_effective(primary, backup, 2, true) == 20);
  assert(room_source_mask(primary, backup, 300000, cfg) == 0);
  assert(std::isnan(room_effective(primary, backup, 0, true)));
  for (uint32_t t = 310000; t <= 430000; t += 30000)
    primary.ingest(21, t, cfg);
  assert(room_source_mask(primary, backup, 430000, cfg) == 1);
  primary.ingest(28, 460000, cfg);
  assert(room_source_mask(primary, backup, 460000, cfg) == 0);
  primary.ingest(room_nan(), 490000, cfg);
  assert(!primary.usable(490000, cfg));
  // Identical new measurements keep the source fresh; stale data cannot revive
  // a recovered source without a new full recovery window.
  RoomSample wrap;
  uint32_t start = UINT32_MAX - 90000u;
  for (uint32_t delta = 0; delta <= 120000; delta += 30000)
    wrap.ingest(21, start + delta, cfg);
  assert(wrap.usable(start + 120000, cfg));
  assert(!wrap.usable(start + 300000, cfg));
  wrap.ingest(21, start + 310000, cfg);
  assert(!wrap.usable(start + 310000, cfg));

  RoomAckPolicy ack;
  ack.tick(0, false, false, 0, true, false);
  assert(ack.request() == -1);
  ack.tick(1000, true, false, 1, false, true);
  assert(ack.request() == -1);  // manual/boot-disabled, no auto-enable
  ack.tick(2000, true, true, 2, true, false);
  assert(ack.request() == 0);
  ack.attempted(2000, 2, true);
  ack.tick(3000, true, true, 2, true, false);
  assert(ack.request() == -1 && !ack.auto_disabled());
  ack.tick(7000, true, false, 3, true, false);
  assert(ack.auto_disabled() && ack.request() == -1);
  ack.tick(12000, true, false, 4, false, false);
  assert(ack.request() == -1);  // no successful temperature transmission
  ack.tick(17000, true, false, 5, false, true);
  assert(ack.request() == 1);
  ack.attempted(17000, 5, true);
  ack.tick(22000, true, true, 6, false, true);
  assert(!ack.auto_disabled());
  ack.tick(27000, true, false, 7, false, true);
  assert(ack.request() == -1);  // manual off respected

  RoomAckPolicy failed;
  for (uint32_t t = 1000; t <= 61000; t += 30000) {
    failed.tick(t, true, true, 1, true, false);
    assert(failed.request() == 0);
    failed.attempted(t, 1, false);
  }
  failed.tick(91000, true, true, 2, true, false);
  assert(failed.request() == -1 && failed.retry_exhausted());
  // Defaults: a Home Assistant sensor that only reports on change (here every
  // 20 min) stays valid; one silent for more than 60 min does not.
  RoomSampleConfig ha;
  RoomSample kitchen;
  kitchen.ingest(21.0f, 0, ha);
  assert(kitchen.usable(0, ha));  // first value right after boot
  for (uint32_t t = 20u * 60000u; t <= 6u * 3600000u; t += 20u * 60000u) {
    kitchen.ingest(21.0f + float((t / 60000u) % 3) * 0.1f, t, ha);
    assert(kitchen.usable(t + 19u * 60000u, ha));
  }
  assert(!kitchen.usable(6u * 3600000u + 61u * 60000u, ha));

  // Home Assistant restart: the source is "unavailable" (NaN) for a while and
  // then reports again. The last good value stays valid meanwhile; only the
  // normal timeout ends it. NaN does not refresh the data age either.
  RoomSample restart;
  restart.ingest(21.0f, 0, ha);
  restart.ingest(room_nan(), 60000, ha);
  assert(restart.usable(60000, ha) && restart.value() == 21.0f);
  assert(restart.age_seconds(60000) == 60.0f);
  restart.ingest(21.2f, 5u * 60000u, ha);
  assert(restart.usable(5u * 60000u, ha) && restart.value() == 21.2f);
  restart.ingest(room_nan(), 6u * 60000u, ha);
  assert(!restart.usable(5u * 60000u + 3600000u, ha));  // still times out
  restart.ingest(21.3f, 70u * 60000u, ha);
  assert(restart.usable(70u * 60000u, ha));  // first new value after timeout

  // Neutral fallback: room temperature if valid, else active setpoint, else base.
  assert(room_value_to_send(21.4f, true, 20.0f, 19.0f) == 21.4f);
  assert(room_value_to_send(room_nan(), true, 20.0f, 19.0f) == 20.0f);
  assert(room_value_to_send(room_nan(), true, room_nan(), 19.0f) == 19.0f);
  assert(std::isnan(room_value_to_send(room_nan(), true, room_nan(), room_nan())));
  assert(std::isnan(room_value_to_send(room_nan(), false, 20.0f, 19.0f)));

  // Fault delay: boot counts as fault time from start; a short gap never acts.
  FaultDelay delay;
  delay.start(1000);
  assert(!delay.update(true, 120000, 600000));   // boot, sensors not valid yet
  assert(!delay.update(false, 150000, 600000));  // valid
  assert(!delay.update(true, 160000, 600000));   // short gap
  assert(!delay.update(true, 700000, 600000));
  assert(delay.update(true, 760000, 600000));    // 10 min of fault
  assert(!delay.update(false, 770000, 600000));
  FaultDelay boot;
  boot.start(0);
  assert(!boot.update(true, 599000, 600000) && boot.update(true, 600000, 600000));

  std::cout << "Room sensor policy checks passed\n";
}
