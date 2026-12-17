// Executes the actual ESPHome control_event lambda with simulated I/O and time.
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <functional>
#include <iostream>
#include <string>
#include <vector>

uint32_t clock_ms = 100;
uint32_t millis() { return clock_ms; }
#define id(x) x
#define ESP_LOGI(...) (void) 0
struct Input { bool state = false; bool known = true; bool has_state() { return known; } };
struct Relay {
  bool state = false;
  std::function<void()> guard = [] {};
  void turn_on() { guard(); state = true; }
  void turn_off() { state = false; }
};
struct MQTT {
  struct Message { std::string topic, payload; uint8_t qos; bool retained; };
  std::vector<Message> messages;
  std::vector<std::string> events;
  void publish(const std::string &topic, const std::string &payload, uint8_t qos = 0, bool retained = false) {
    messages.push_back({topic, payload, qos, retained});
    if (topic == "Observatory/roof-esp/event") events.push_back(payload);
  }
  void publish(const std::string &topic, const char *payload, size_t length, uint8_t qos = 0, bool retained = false) {
    publish(topic, std::string(payload, length), qos, retained);
  }
  // Mirror ESPHome's competing payload-length overload so accidental
  // char*/char* calls fail the -Werror build rather than truncate events.
  void publish(const char *topic, const char *payload, size_t length, uint8_t qos = 0, bool retained = false) {
    publish(std::string(topic), std::string(payload, length), qos, retained);
  }
};
struct Script { void execute() {} };
struct Controller {
  Input di1, di2, di8;
  bool restore_power = false;
  Relay relay1, relay2, relay3;
  MQTT roof_mqtt;
  Script publish_fault, publish_recovery_state;
  // GENERATED_GLOBALS
  Controller() {
    control_ready = true; relay3.state = true;
    solo_dry = heartbeat_ok = true;
    heartbeat_ms = millis();
    solo_expiry_ms = millis() + 30000;
    relay1.guard = [&] { assert(!relay2.state && motion_enabled && relay3.state && !fault_latched && di1.known && di2.known && !di1.state); };
    relay2.guard = [&] { assert(!relay1.state && motion_enabled && relay3.state && !fault_latched && di1.known && di2.known && !di2.state); };
  }
  void handle(const std::string &event) {
    // GENERATED_CONTROL
  }
  void after(uint32_t dt, const std::string &event = "tick") { clock_ms += dt; handle(event); }
  void limits(bool open, bool closed) { di1.state = open; di2.state = closed; handle("limits"); }
  void start(const std::string &direction = "close") { handle(direction); after(300); }
  void overlap() { limits(true, true); assert(!relay1.state && !relay2.state); }
  void recover() { limits(false, false); after(2000); assert(!relay1.state && !relay2.state); after(300); }
};

int main(int argc, char **argv) {
  assert(argc == 2);
  std::string scenario = argv[1];
  Controller c;
  if (scenario.find("rearm_") == 0) {
    c.start("open"); c.limits(true,false); c.after(2000);
    assert(c.rearm_allowed);
    Controller r;
    r.rearm_allowed = c.rearm_allowed;
    r.di1.state = true;
    r.restore_power = scenario != "rearm_no_power";
    r.relay3.state = false;
    r.solo_dry = r.heartbeat_ok = false;
    r.handle("boot");
    r.after(1999);
    assert(!r.protected_open && !r.relay1.state && !r.relay2.state && !r.relay3.state);
    if (scenario == "rearm_abort") r.handle("stop");
    if (scenario == "rearm_disabled") r.motion_enabled = false;
    if (scenario == "rearm_conflict") r.limits(true,true);
    if (scenario == "rearm_unknown") r.di1.known = false;
    if (scenario == "rearm_closed") r.limits(false,true);
    if (scenario == "rearm_partial") r.limits(false,false);
    if (scenario == "rearm_fault") r.fault_latched = true;
    if (scenario == "rearm_held") r.di8.state = true;
    if (scenario == "rearm_wet") r.solo_stamp = 1;
    r.after(1);
    if (scenario == "rearm_restore") {
      assert(r.protected_open && r.relay3.state && !r.relay2.state);
      r.handle("stop"); r.after(30000);
      assert(!r.protected_open && !r.rearm_allowed && !r.requested_motion);
    } else if (scenario == "rearm_dry") {
      assert(r.protected_open && r.boot_wait);
      r.solo_dry = r.heartbeat_ok = true;
      r.after(1); assert(!r.boot_wait && !r.requested_motion);
      r.heartbeat_ok = false; r.after(1);
      assert(r.safety_trip && r.requested_motion==2);
    } else if (scenario == "rearm_timeout") {
      r.after(27999); assert(!r.requested_motion);
      r.after(1); assert(r.safety_trip && r.requested_motion==2);
    } else if (scenario == "rearm_wet") {
      assert(r.safety_trip && !r.relay2.state);
      r.after(300); assert(r.relay2.state && !r.rearm_allowed);
      r.limits(false,true); r.after(1999);
      assert(r.relay3.state && !r.relay2.state);
      r.after(1);
      assert(!r.relay3.state && r.close_result=="closed" && r.safety_trip);
      r.handle("power_off"); assert(r.close_result=="closed");
    } else {
      r.after(30000);
      assert(!r.rearm_allowed && !r.protected_open && !r.requested_motion && !r.safety_trip && !r.relay3.state);
    }
    assert(!r.relay1.state);
  } else if (scenario == "rain_trip") {
    c.start("open"); assert(c.relay1.state);
    c.solo_dry = false; c.handle("tick"); assert(!c.relay1.state && c.safety_trip);
    c.after(300, "open"); assert(c.relay2.state);
    c.solo_dry = true; c.handle("open"); assert(c.relay2.state);
    c.limits(false,true); c.after(2000); c.handle("clear"); assert(!c.safety_trip);
  } else if (scenario == "stale_solo") {
    c.solo_expiry_ms = millis()+1000;
    c.start("open"); c.after(700);
    assert(!c.relay1.state && c.safety_trip && c.requested_motion==2);
    c.after(299); assert(!c.relay2.state);
    c.after(1); assert(c.relay2.state);
    c.handle("power_off"); c.after(1000);
    assert(!c.relay2.state && !c.close_episode_active);
  } else if (scenario == "heartbeat_loss") {
    c.solo_expiry_ms += 10000;
    c.start("open"); c.limits(true,false); c.after(2000); c.after(27700);
    assert(c.safety_trip && c.requested_motion == 2);
    c.handle("stop"); c.after(500); assert(!c.relay2.state && !c.close_episode_active);
  } else if (scenario == "blocked_open") {
    c.solo_dry = false; c.start("open"); assert(!c.protected_open && !c.relay1.state);
    c.solo_dry = true; c.heartbeat_ok = false; c.start("open"); assert(!c.relay1.state);
    c.start(); assert(c.relay2.state);
  } else if (scenario == "normal_close") {
    c.limits(true, false); c.start(); assert(c.relay2.state);
    c.limits(false, false); c.limits(false, true); c.after(2000);
    assert(!c.relay2.state && !c.relay3.state && c.close_result == "closed" && !c.close_episode_active);
    c.relay3.turn_on(); c.after(3000); assert(c.relay3.state);
  } else if (scenario == "transient_close") {
    c.start(); c.overlap(); assert(c.fault_latched && c.requested_motion == 2);
    c.limits(false, false); c.after(1999); assert(!c.relay2.state && c.fault_latched);
    c.after(1); assert(!c.fault_latched && !c.relay2.state && c.close_retry_count == 1);
    c.after(299); assert(!c.relay2.state); c.after(1); assert(c.relay2.state);
    c.limits(false, true); c.after(2000); assert(c.close_result == "closed");
  } else if (scenario == "recovery_chatter") {
    c.start(); c.overlap(); c.limits(false, false); c.after(1990);
    c.overlap(); c.limits(false, false); c.after(1990); assert(c.fault_latched);
    c.after(10); c.after(300); assert(c.relay2.state && c.close_retry_count == 1);
  } else if (scenario == "recovery_pattern_changes") {
    c.start(); c.overlap(); c.limits(false, false); c.after(1999);
    c.limits(false, true); c.after(1999); assert(c.fault_latched && c.close_episode_active);
    c.after(1); assert(c.close_result == "closed" && !c.relay2.state);
  } else if (scenario == "already_closed_recovery") {
    c.start(); c.overlap(); c.limits(false, true); c.after(2000);
    assert(!c.relay2.state && c.close_result == "closed" && c.close_retry_count == 0);
  } else if (scenario == "retry_exhaustion") {
    c.start(); c.overlap(); c.recover(); c.overlap(); c.recover();
    assert(c.close_retry_count == 2 && c.relay2.state);
    c.overlap(); assert(c.last_fault_code == "CLOSE_RECOVERY_EXHAUSTED" && !c.close_episode_active);
    c.limits(false, false); c.after(5000); c.handle("close");
    assert(c.fault_latched && !c.relay2.state && c.close_result == "failed");
  } else if (scenario == "duplicate_deadline") {
    c.start(); c.after(40000); c.handle("close");
    c.after(49700); assert(c.last_fault_code == "TIMEOUT_CLOSE" && !c.relay2.state);
  } else if (scenario == "recovery_deadline") {
    c.start(); c.after(88000); c.overlap(); c.limits(false, false); c.after(1700);
    assert(c.last_fault_code == "TIMEOUT_CLOSE" && !c.relay2.state);
    c.after(5000); assert(c.fault_latched);
  } else if (scenario == "persistent_conflict_deadline") {
    c.start(); c.overlap(); c.after(89700);
    assert(c.last_fault_code == "TIMEOUT_CLOSE" && c.close_result == "failed");
  } else if (scenario == "duplicate_retry_budget") {
    c.start(); c.overlap(); c.recover(); c.overlap(); c.handle("close"); c.recover();
    c.handle("close"); c.overlap(); assert(c.last_fault_code == "CLOSE_RECOVERY_EXHAUSTED");
  } else if (scenario == "stop_recovery" || scenario == "disable_recovery" || scenario == "power_recovery") {
    c.start(); c.overlap(); c.limits(false, false);
    if (scenario == "disable_recovery") { c.motion_enabled = false; c.handle("disable"); }
    else if (scenario == "power_recovery") { c.relay3.state = false; c.handle("power_off"); }
    else c.handle("stop");
    c.motion_enabled = true; c.relay3.state = true; c.after(5000); c.after(300);
    assert(!c.relay2.state && c.requested_motion == 0 && c.close_result == "cancelled");
  } else if (scenario == "stop_deadtime") {
    c.handle("close"); c.after(150, "stop"); c.after(1000);
    assert(!c.relay2.state && !c.motor_preparing);
  } else if (scenario == "power_deadtime") {
    c.handle("close"); c.relay3.state = false; c.after(300);
    c.relay3.state = true; c.after(1000); assert(!c.relay2.state && !c.close_episode_active);
  } else if (scenario == "limit_deadtime") {
    c.handle("close"); c.limits(false, true); c.after(2000);
    assert(!c.relay2.state && c.close_result == "closed");
  } else if (scenario == "reversal") {
    c.start("open"); assert(c.relay1.state);
    c.handle("close"); assert(!c.relay1.state && !c.relay2.state);
    c.after(299); assert(!c.relay2.state); c.after(1); assert(c.relay2.state);
  } else if (scenario == "opening_conflict") {
    c.start("open"); c.overlap(); c.recover();
    assert(!c.relay1.state && !c.relay2.state && !c.fault_latched);
    c.start("open"); assert(c.relay1.state);
  } else if (scenario == "open_cancels_pending_close") {
    c.start(); c.overlap(); c.handle("open"); c.recover(); assert(!c.relay2.state);
  } else if (scenario == "idle_conflict") {
    c.overlap(); c.recover(); assert(!c.fault_latched && !c.relay2.state);
  } else if (scenario == "close_during_conflict") {
    c.overlap(); c.handle("close"); c.recover(); assert(c.relay2.state);
  } else if (scenario == "permanent_fault_preserved") {
    c.fault_latched = true; c.last_fault_code = "TIMEOUT_OPEN";
    c.overlap(); c.limits(false, false); c.after(5000); c.handle("close");
    assert(c.last_fault_code == "TIMEOUT_OPEN" && !c.relay2.state);
  } else if (scenario == "fault_clear_conflict") {
    c.fault_latched = true; c.last_fault_code = "TIMEOUT_CLOSE";
    c.overlap(); c.handle("clear"); assert(c.last_fault_code == "TIMEOUT_CLOSE");
    c.limits(false, false); c.handle("clear"); assert(!c.fault_latched);
    c.after(5000); assert(!c.relay2.state);
  } else if (scenario == "fault_clear_stability") {
    c.overlap(); c.limits(false, false); c.handle("clear");
    c.after(1999); assert(c.fault_latched); c.after(1); assert(!c.fault_latched);
  } else if (scenario == "unknown_inputs") {
    c.di1.known = false; c.start(); assert(!c.relay2.state);
    c.di1.known = true; c.start(); assert(c.relay2.state);
    c.di2.known = false; c.handle("limits"); assert(!c.relay2.state && c.last_fault_code == "LIMITS_UNKNOWN");
  } else if (scenario == "no_power") {
    c.relay3.state = false; c.start(); assert(!c.relay2.state);
  } else if (scenario == "disabled") {
    c.motion_enabled = false; c.start(); assert(!c.relay2.state);
  } else if (scenario == "open_timeout") {
    c.start("open"); c.after(89700); assert(c.last_fault_code == "TIMEOUT_OPEN" && !c.relay1.state);
  } else if (scenario == "clock_wrap") {
    clock_ms = UINT32_MAX - 100; c.start(); assert(c.relay2.state);
    c.overlap(); c.recover(); assert(c.relay2.state); c.after(87400);
    assert(c.last_fault_code == "TIMEOUT_CLOSE" && !c.relay2.state);
  } else if (scenario == "boot_no_resume") {
    c.fault_latched = true; c.last_fault_code = "BOTH_LIMITS";
    c.handle("boot"); c.after(2000); c.after(300);
    assert(!c.fault_latched && !c.relay2.state && !c.close_episode_active);
  } else if (scenario == "close_edge_before_open_edge") {
    c.start(); c.limits(false, true); assert(!c.relay2.state && c.close_episode_active);
    c.after(15); c.overlap(); c.recover(); assert(c.relay2.state);
  } else if (scenario == "open_edge_before_close_edge") {
    c.start(); c.limits(true, false); c.after(15); c.overlap(); c.recover(); assert(c.relay2.state);
  } else if (scenario == "single_close_limit_blip") {
    c.start(); c.limits(false, true); c.after(1000); c.limits(false, false);
    c.after(300); assert(c.relay2.state && c.close_retry_count == 1);
    c.limits(false, true); c.after(2000); assert(c.close_result == "closed");
  } else if (scenario == "single_limit_blip_budget") {
    c.start();
    for (int i = 0; i < 2; i++) { c.limits(false, true); c.after(10); c.limits(false, false); c.after(300); }
    c.limits(false, true); c.after(10); c.limits(false, false);
    assert(c.last_fault_code == "CLOSE_RECOVERY_EXHAUSTED" && !c.relay2.state);
  } else if (scenario == "single_open_limit_blip") {
    c.start("open"); c.limits(true, false); c.after(10); c.limits(false, false); c.after(1000);
    assert(!c.relay1.state && c.requested_motion == 0);
  } else { assert(false && "unknown scenario"); }
  for (const auto &message : c.roof_mqtt.messages) {
    assert(message.qos == 1);
    assert(message.retained == (message.topic != "Observatory/roof-esp/event"));
    if (message.topic == "Observatory/roof-esp/event" || message.topic == "Observatory/roof-esp/last_event") {
      assert(message.payload.size() > 1 && message.payload.front() == '{' && message.payload.back() == '}');
    }
  }
  for (const auto &payload : c.roof_mqtt.events) std::cout << payload << '\n';
}
