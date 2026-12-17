// Embedded verbatim in roof-esp.yaml's control_event lambda.
// All deadlines use unsigned elapsed time so millis() wrap is safe.
if (!id(control_ready)) return;
const uint32_t now = millis();
const bool known = id(di1).has_state() && id(di2).has_state();
const bool open_limit = known && id(di1).state;
const bool close_limit = known && id(di2).state;
const bool conflict = open_limit && close_limit;
const int limits = known ? (open_limit ? 1 : 0) + (close_limit ? 2 : 0) : -1;

auto report = [&](const std::string &reason) {
  id(last_control_event) = reason;
  char payload[512];
  snprintf(payload, sizeof(payload),
           "{\"event\":\"%s\",\"uptime_ms\":%lu,\"open_limit\":%d,"
           "\"close_limit\":%d,\"limits_known\":%d,\"enabled\":%d,\"power\":%d,"
           "\"open_motor\":%d,\"close_motor\":%d,\"request\":%d,\"retries\":%d,\"overlaps\":%lu,\"fault\":\"%s\","
           "\"close_result\":\"%s\"}",
           reason.c_str(), (unsigned long) now, open_limit, close_limit, known,
           id(motion_enabled), id(relay3).state, id(relay1).state, id(relay2).state, id(requested_motion),
           id(close_retry_count), (unsigned long) id(limit_overlap_count),
           id(last_fault_code).c_str(), id(close_result).c_str());
  ESP_LOGI("roof.control", "%s", payload);
  id(roof_mqtt).publish(std::string("${base_topic}/event"), std::string(payload), 1, false);
  id(roof_mqtt).publish(std::string("${base_topic}/last_event"), std::string(payload), 1, true);
  id(publish_recovery_state).execute();
};
auto motors_off = [&]() {
  if (id(relay1).state) id(relay1).turn_off();
  if (id(relay2).state) id(relay2).turn_off();
  id(motor_preparing) = false;
};
auto cancel = [&](const std::string &reason) {
  const bool was_pending = id(requested_motion) != 0 || id(close_episode_active);
  motors_off();
  if (id(close_episode_active)) id(close_result) = "cancelled";
  id(requested_motion) = 0;
  id(close_episode_active) = false;
  id(target_confirming) = false;
  if (was_pending || event == "stop") report(reason);
};
auto latch = [&](const std::string &code) {
  motors_off();
  if (id(close_episode_active)) id(close_result) = "failed";
  id(requested_motion) = 0;
  id(close_episode_active) = false;
  id(target_confirming) = false;
  id(fault_latched) = true;
  id(last_fault_code) = code;
  id(publish_fault).execute();
  id(roof_mqtt).publish(std::string("${base_topic}/fault_code"), code, 1, true);
  report("FAULT_LATCHED");
};

auto disarm = [&]() {
  id(rearm_allowed) = false;
  id(boot_pending) = false;
  id(boot_wait) = false;
  id(protected_open) = false;
};
if (event == "boot") {
  id(boot_ms) = now;
  id(boot_pending) = id(rearm_allowed);
  id(open_tracking) = false;
}
// Explicit operator stops take precedence over all automatic recovery.
if (event == "stop" || event == "disable" || event == "power_off") {
  disarm();
  cancel(event == "stop" ? "STOPPED" : event == "disable" ? "DISABLED" : "POWER_OFF");
}
if (id(boot_pending)) {
  const bool abort_known = id(di8).has_state();
  if (!id(motion_enabled) || id(fault_latched) || conflict || close_limit ||
      (abort_known && id(di8).state) || id(relay1).state || id(relay2).state ||
      uint32_t(now - id(boot_ms)) >= 10000UL) {
    disarm();
    report("BOOT_REARM_BLOCKED");
  } else if (!open_limit || !abort_known) {
    id(open_tracking) = false;
  } else if (!id(open_tracking)) {
    id(open_tracking) = true;
    id(open_since_ms) = now;
  } else if (event == "tick" && uint32_t(now - id(open_since_ms)) >= ${limit_recovery_ms}UL) {
    // Restore protection only. Never replay a saved motion direction.
    id(boot_pending) = false;
    if (${restore_protected_power} && !id(relay3).state) id(relay3).turn_on();
    if (id(relay3).state) {
      id(protected_open) = true;
      id(boot_wait) = true;
      report("BOOT_REARMED");
    } else {
      disarm();
      report("BOOT_REARM_NO_POWER");
    }
  }
}
if (!id(motion_enabled) || (!id(relay3).state && !id(boot_pending))) {
  disarm();
  cancel(!id(motion_enabled) ? "DISABLED" : "POWER_OFF");
}

if (limits != id(last_limit_pattern)) {
  id(last_limit_pattern) = limits;
  id(valid_limits_tracking) = false;
  if (conflict) id(limit_overlap_count)++;
  report("LIMITS_CHANGED");
}
if (event == "snapshot" || event == "boot") report("STATE_SNAPSHOT");

if (id(solo_dry) && int32_t(now - id(solo_expiry_ms)) >= 0) id(solo_dry) = false;
if (uint32_t(now - id(heartbeat_ms)) >= 30000UL) id(heartbeat_ok) = false;
const bool healthy = id(solo_dry) && id(heartbeat_ok);
if (event == "clear") {
  // A clear never starts motion, bypasses conflicting inputs, or shortcuts
  // the two-second stable recovery period for BOTH_LIMITS.
  if (!known || conflict || id(relay1).state || id(relay2).state) {
    report("FAULT_CLEAR_REJECTED");
  } else if (id(safety_trip) && healthy && close_limit && !id(close_episode_active)) {
    id(safety_trip) = false;
    report("PROTECTION_RESET");
  } else if (id(fault_latched) && id(last_fault_code) != "BOTH_LIMITS") {
    cancel("FAULT_CLEAR_CANCELLED_REQUEST");
    id(fault_latched) = false;
    id(last_fault_code) = "0";
    id(publish_fault).execute();
    id(roof_mqtt).publish(std::string("${base_topic}/fault_code"), std::string("0"), 1, true);
    report("FAULT_CLEARED_MANUALLY");
  }
}

// Only a previously accepted opening can trigger a new protective close.
// Consume that permission once, even if closure is blocked or aborted.
if (id(requested_motion) == 1 && uint32_t(now - id(motion_started_ms)) >= ${open_timeout_ms}UL) {
  latch("TIMEOUT_OPEN");
  return;
}
// Wait only for missing startup data. A wet reading ends the wait immediately.
if (id(boot_wait) && (healthy || (id(solo_stamp) && !id(solo_dry)) ||
    uint32_t(now - id(boot_ms)) >= 30000UL)) id(boot_wait) = false;
const bool trip = id(protected_open) && !healthy && !id(boot_wait);
if (trip) {
  disarm();
  id(safety_trip) = true;
  if (id(requested_motion) == 1) cancel("PROTECTION_STOP_OPEN");
  report(!id(solo_dry) ? "AAG_UNSAFE_OR_STALE" : "TELINOX_LOST");
}
if (event == "open" && (!healthy || id(safety_trip))) report("OPEN_BLOCKED_PROTECTION");
if (trip || (event == "open" && healthy && !id(safety_trip)) || event == "close") {
  const int direction = !trip && event == "open" ? 1 : 2;
  if (direction == 1 && id(close_episode_active)) cancel("CLOSE_CANCELLED_BY_OPEN_COMMAND");
  const bool recoverable = id(fault_latched) && id(last_fault_code) == "BOTH_LIMITS";
  if (!known || !id(motion_enabled) || !id(relay3).state ||
      (id(fault_latched) && !(direction == 2 && recoverable))) {
    report("COMMAND_REJECTED");
  } else if (id(requested_motion) != direction) {
    cancel("SUPERSEDED");
    id(requested_motion) = direction;
    id(boot_pending) = false;
    id(boot_wait) = false;
    id(rearm_allowed) = false;
    if (direction == 1) id(protected_open) = true;
    id(motion_started_ms) = now;
    if (direction == 2) {
      id(close_episode_active) = true;
      id(close_started_ms) = now;
      id(close_retry_count) = 0;
      id(close_result) = "pending";
    }
    report(direction == 1 ? "OPEN_REQUESTED" : "CLOSE_REQUESTED");
  }
  // Repeated commands for an active request do not reset its deadline
  // or retry budget, including while it is waiting for limit recovery.
}

if (!known) {
  id(valid_limits_tracking) = false;
  if (id(requested_motion) != 0) latch("LIMITS_UNKNOWN");
  return;
}
// A nonrecoverable fault must never be overwritten by a later overlap.
if (id(fault_latched) && id(last_fault_code) != "BOTH_LIMITS") {
  cancel("FAULT_BLOCKED");
  return;
}

// The close deadline includes all delays, recovery pauses and retries.
if (id(close_episode_active) && uint32_t(now - id(close_started_ms)) >= ${close_timeout_ms}UL) {
  latch("TIMEOUT_CLOSE");
  return;
}
if (conflict) {
  motors_off();
  id(target_confirming) = false;
  id(valid_limits_tracking) = false;
  if (id(requested_motion) == 1) cancel("OPEN_CANCELLED_BY_LIMIT_CONFLICT");
  if (id(close_episode_active) && id(close_retry_count) >= ${close_max_retries}) {
    latch("CLOSE_RECOVERY_EXHAUSTED");
    return;
  }
  if (!id(fault_latched)) {
    id(fault_latched) = true;
    id(last_fault_code) = "BOTH_LIMITS";
    if (id(close_episode_active)) id(close_result) = "recovering";
    id(publish_fault).execute();
    id(roof_mqtt).publish(std::string("${base_topic}/fault_code"), std::string("BOTH_LIMITS"), 1, true);
    report("LIMIT_CONFLICT_STOPPED");
  } else if (id(close_episode_active)) {
    id(close_result) = "recovering";
  }
  return;
}

if (id(fault_latched)) {  // Only BOTH_LIMITS can reach this branch.
  motors_off();
  if (!id(valid_limits_tracking)) {
    id(valid_limits_tracking) = true;
    id(valid_limits_since_ms) = now;
    report("LIMIT_RECOVERY_WAIT");
  }
  if (uint32_t(now - id(valid_limits_since_ms)) < ${limit_recovery_ms}UL) return;
  if (id(close_episode_active) && close_limit) {
    // This endpoint has already been stable for the recovery period.
    id(target_confirming) = true;
    id(target_since_ms) = id(valid_limits_since_ms);
  }
  id(fault_latched) = false;
  id(last_fault_code) = "0";
  id(valid_limits_tracking) = false;
  id(publish_fault).execute();
  id(roof_mqtt).publish(std::string("${base_topic}/fault_code"), std::string("0"), 1, true);
  report("LIMIT_CONFLICT_CLEARED");
  if (id(close_episode_active) && !close_limit) {
    id(close_retry_count)++;
    id(close_result) = "pending";
    report("CLOSE_RETRY");
  }
}

if (id(requested_motion) == 0) return;
// Limits are examined before energising either motor; they also stop it
// immediately on a filtered input edge, rather than waiting for the tick.
if ((id(requested_motion) == 1 && open_limit) ||
    (id(requested_motion) == 2 && close_limit)) {
  const bool closing = id(requested_motion) == 2;
  motors_off();
  // Keep the request while independently filtered inputs settle. If the
  // other input then rises, BOTH_LIMITS still owns the pending close.
  if (!id(target_confirming)) {
    id(target_confirming) = true;
    id(target_since_ms) = now;
    report("TARGET_LIMIT_CONFIRMING");
  }
  if (uint32_t(now - id(target_since_ms)) < ${limit_recovery_ms}UL) return;
  id(target_confirming) = false;
  id(requested_motion) = 0;
  id(close_episode_active) = false;
  if (closing) {
    disarm();
    id(close_result) = "closed";
  } else {
    id(rearm_allowed) = id(protected_open);
  }
  report(closing ? "CLOSE_COMPLETE" : "OPEN_COMPLETE");
  // Only the completed close owns this shutdown. Leave power available
  // for deliberate startup while parked and for every unconfirmed retry.
  if (closing && close_limit && !open_limit && !id(relay1).state &&
      !id(relay2).state && id(relay3).state) {
    id(relay3).turn_off();
    report("CLOSED_POWER_OFF");
  }
  return;
}
if (id(target_confirming)) {
  id(target_confirming) = false;
  if (id(requested_motion) == 1) {
    cancel("OPEN_CANCELLED_BY_LIMIT_BLIP");
    return;
  }
  if (id(close_retry_count) >= ${close_max_retries}) {
    latch("CLOSE_RECOVERY_EXHAUSTED");
    return;
  }
  id(close_retry_count)++;
  report("CLOSE_LIMIT_BLIP_RETRY");
}
if (!id(motion_enabled) || !id(relay3).state) {
  cancel("INTERLOCK_BLOCKED");
  return;
}

const bool running = id(requested_motion) == 1 ? id(relay1).state : id(relay2).state;
if (running) return;
if (!id(motor_preparing)) {
  motors_off();
  id(motor_preparing) = true;
  id(motor_prepare_since_ms) = now;
  report("MOTOR_DEADTIME");
  return;
}
if (uint32_t(now - id(motor_prepare_since_ms)) < ${reversal_deadtime_ms}UL) return;
// All conditions above have been checked again after the deadtime.
id(motor_preparing) = false;
if (id(requested_motion) == 1) id(relay1).turn_on();
else id(relay2).turn_on();
report(id(requested_motion) == 1 ? "OPEN_STARTED" : "CLOSE_STARTED");
