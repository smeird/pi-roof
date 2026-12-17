# Roof firmware

`roof-esp.yaml` is the reviewable ESPHome configuration for the WaveShare roof controller. The repo copy uses `!secret` references; live credentials and raw backups must stay outside Git. Required keys are `roof_api_key`, `roof_ota_password`, `roof_mqtt_username`, and `roof_mqtt_password`. Existing credentials are preserved when updating the live ESPHome file.

## Control and recovery

Relay3 is the shared 12V supply. A confirmed protected opening permits automatic restoration of relay3 on reboot. Other auxiliary relays are not restored. A normal, rain, watchdog or recovery close switches relay3 off only after the controller reports CLOSE_COMPLETE with the closed limit stable for two seconds and both motor outputs off. CLOSED_POWER_OFF records the logical switch state. A close command even when already closed will also complete this sequence. Idle closed ticks do not prevent deliberate power-up for the next session. A failed or aborted closure does not trigger this automatic shutdown.

Every device fed by relay3 loses power together. The controller does not verify park or software shutdown of downstream equipment. Finish normal shutdown of those devices before closing. For emergency operation verify that all loads tolerate sudden power loss and that the ESP and both limits operate independently of this supply. Automatic recovery requires power to have returned and a functioning controller. It provides no surge suppression.

Every open route needs a current dry Solo reading and healthy Telinox service. The ESP32 checks the Solo JSON endpoint over local HTTP in a separate task every five seconds. Only a positive sensor count with rainSafe Safe and a fresh UTC dataGMTTime permits opening. Repeated timestamps cannot extend the deadline. Allow for a one-second timestamp resolution margin on the 30-second limit. Check controller clock sync if samples are rejected. The rain input is independent of forecast, cloud and global safety flags.

Every ten seconds the controller sends a fresh challenge under watchdog/challenge. Node-RED on data checks Telinox HTTPS readiness and a fresh advancing status timestamp, available control and clear fault latch. It echoes the nonce on watchdog/response without retaining it. The ESP accepts it once within eight seconds. No valid response for 30 seconds from challenge issuance means unhealthy. This verifies service availability, not that automation is enabled, the active profile is correct or a session is progressing. Protect MQTT publication privileges and the local network.

An accepted opening arms protection. Loss of either signal requests one interlocked close and inhibits reopening. Use fault_clear after stable closure and recovery of both inputs. No automatic reopen. Stop/disable/power-off cancel automatic motion and disarm, even with the roof exposed. Loss of power, a mechanical fault or a controller reset can leave the roof exposed. Network client reboot timeouts are disabled. Check the Roof protection text sensor and event log. A safety trip reports TRIPPED independently of the motor fault latch. Manual close remains available subject to the normal interlocks.

After a protected opening reaches the open limit and passes endpoint confirmation, rearm_allowed records permission to recover protection. Stop, disable, power-off, closure or a trip revoke it. ESPHome checks the marker every 50ms and flushes changes without the normal flash batching delay. A sudden reset during a write can lose the latest change. Always isolate motor power for maintenance.

On reboot both motor outputs remain off. Within ten seconds the controller needs two continuous seconds of open-only limits and a released, known abort input, with motion enabled and no fault. With restore_protected_power enabled it can then turn on relay3 only. With that option disabled it requires the supply already on. Never resume interrupted travel. After rearming, wet data triggers the normal protective close, and missing rain or heartbeat data trips at 30 seconds from boot. Fresh healthy inputs end the startup wait early. Verify BOOT_REARMED, Armed and actual supply voltage during supervised commissioning. Open - disarmed indicates no autonomous closure.

Before unattended use, supervise a dry open and controlled loss of each protection input separately, verify motor stop, reversal delay, limit confirmation, abort and trip reset, and test the independent means of securing the roof on controller or power failure.

## Live weather on data

The stock ESPHome web page shows AAG Solo rain, Telinox watchdog and Roof protection. A green reply means the ESP accepted a challenge response. Neither that reply nor a logical power state proves motor travel. The five-second nonretained safety report is independent of the motor loop. It includes source UTC seconds, the last accepted challenge time, limit validity, arming and power. Reboot recovery indicates saved permission in memory.

Update Node-RED with weather.cjs apply on data. GET /api/roof/safety supplies the latest ESP report, independent Solo observation and up to 64 recent events. It has no actuation route. Restrict HTTP and MQTT access to trusted hosts and allow only the controller to publish its event and safety topics. Configure Telinox with --roof-safety-url http://10.0.179.17:1880/api/roof/safety on the trusted observatory network. With no URL, telemetry or fresh proof, automation stays blocked. Verify actual controller reports before use. History during network outages can have gaps.

Run node nodered/weather.cjs dry on data to review changed node IDs, then use apply to deploy with revision checking and a private backup. The observing conditions API reads the Solo and SQM plus roofweather/loop from WeeWX. Expired properties fail after 30 seconds. Sensor ages are case insensitive and use the source UTC time, or the live receipt time for SQM. Cloud cover uses the oldest input. The rainrate field is a binary wet indicator for the Telinox zero threshold. Do not use it as a calibrated rate. Wind values convert km/h to m/s and gust includes the 30-second peak of live wind samples.

On weatherpi, run python3 install-roof-weather.py --check, then run with --install as root. This adds a separate nonretained loop publisher and restarts WeeWX, preserving weather/loop for archives. Confirm advancing temperature, wind and pressure sample times on data. Roll back using the printed root backup, removing only the installed roof_live.py module and restarting WeeWX. Node-RED rollback should restore only changed nodes from the private backup after checking the current revision.

`roof-control.cpp.inc` is embedded verbatim in the `control_event` lambda. It runs on limit edges, commands, power-off, boot and a 20ms tick. Commands from MQTT, local buttons, Home Assistant and the device web server all reach it. The GPIO motor outputs are internal, start off on reboot, and additionally use ESPHome's native mutual interlock. Entity names and MQTT command/state topics are preserved.

- Stop both motors immediately when both **filtered** limit signals are active. The existing input filter remains 10ms.
- Clear only `BOTH_LIMITS` automatically after an unchanged, known, nonconflicting input pattern lasts two seconds. Either single endpoint or neither endpoint is a valid pattern. Every new transition restarts that wait.
- Preserve a pending close through that stop. If the closed limit remains active throughout recovery, complete without energising a motor. Otherwise retry closing after the stable period and 300ms motor deadtime. Never resume opening automatically.
- Stop the relevant motor immediately at its destination limit, then require two seconds of endpoint confirmation before completing. This keeps a close pending when separately filtered inputs rise in either order. A disappearing, unconfirmed closed-limit signal consumes a retry and closing restarts through deadtime. A disappearing open-limit signal cancels opening.
- Share a maximum of two close retries across conflicts and unconfirmed close-limit blips. A further interruption latches `CLOSE_RECOVERY_EXHAUSTED`. Each close request has one 90-second deadline covering travel, deadtime, confirmation and recovery. Repeated commands cannot renew that deadline or the retry budget.
- Stop/Abort, disable, relay3 power-off, a superseding open command and reboot cancel the pending close. Power/enable restoration never resumes cancelled motion.
- Turn both relays off, wait 300ms, then recheck enabled, power, fault, known inputs, limits and deadlines before starting either motor. Relay3 must already be on. Turning off either exposed motor switch means Stop.
- `TIMEOUT_OPEN`, `TIMEOUT_CLOSE`, `CLOSE_RECOVERY_EXHAUSTED`, and `LIMITS_UNKNOWN` remain latched. Manual fault clearing requires known, nonconflicting limits and stopped motors, and cannot shorten `BOTH_LIMITS` recovery or start motion.
- A network disconnect does not itself cancel local closure. Local limits, interlocks and deadlines continue to apply. Pending motion is deliberately not persisted across reboot.

These checks use the controller's logical relay/input states; they cannot prove electrical contact state or diagnose the wiring cause of a limit blip.

## Diagnostics

All topics are beneath `Observatory/roof-esp` (the existing `base_topic` substitution):

| Topic | Meaning |
| --- | --- |
| `event` | Nonretained JSON event stream: limit transitions, requests, starts, stops, recovery, retries and failures |
| `last_event` | Retained latest event/state snapshot |
| `close_pending` | Retained `1` while a close episode is pending, including recovery/endpoint confirmation |
| `close_retry_count` | Retained retry count for the latest close request |
| `close_result` | Retained `idle`, `pending`, `recovering`, `closed`, `cancelled`, or `failed` |

Events include controller uptime, both input and motor states, enabled/power state, request direction (0 none, 1 open, 2 close), retry count, overlap count, fault code and close result. Uptime/overlap counts reset on reboot. Events are also written to ESPHome logs. MQTT reconnect/snapshot requests republish current recovery state.

Limit topics remain actual filtered input states. They can flicker before a close is confirmed; consumers that need command completion should use `close_pending` and `close_result` rather than infer successful closure from a single limit message. The updated Node-RED export uses these topics to hold pending close requests through confirmation/recovery and returns permanent faults promptly. Deploy that flow alongside the firmware. Older firmware retains the legacy Node-RED completion behaviour when these topics are absent.

## Editing and verification

```sh
python3 esphome/sync_control.py
python3 -m unittest discover -s tests -p 'test_roof_controller.py' -v
node --test tests/roofApiRecovery.test.mjs
```

The tests extract the real YAML lambda, substitute its configured constants and compile it against simulated ESPHome I/O/time. They cover overlap input ordering, transient/stuck/chattering limits, stable recovery, endpoint confirmation, retry exhaustion, duplicate commands, power/disable/stop cancellation, reversal deadtime, permanent faults, unknown inputs, reboot and clock wrap. Wiring tests verify that exposed motor controls cannot access raw GPIO starts.

After tests, save with ESPHome Device Builder's expected-content check, validate, compile, and verify the read-back configuration. OTA installation reboots the controller; its auxiliary relays default off, so plan for powered equipment before installing. A passing simulation/build does not replace a supervised hardware check of actual limit wiring and motor direction.

The previous live YAML is preserved in Device Builder's version history and a private local backup. To roll back, restore that exact YAML, validate/compile and install it during an appropriate maintenance window. Never copy that raw backup into this repository.
