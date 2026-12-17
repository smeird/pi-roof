# Agent Guidelines

- Keep the stock ESPHome web page for rain and watchdog diagnostics. The safety topic is read-only, nonretained evidence. Never accept a cached status as command authority. Node-RED checks live in tests/weather.test.cjs.

- Every accepted roof opening requires fresh direct Solo rain safety and a Telinox challenge response. Preserve stop/disable/power-off cancellation, confirmed-open reboot checks and one-shot protective closure. See esphome/README.md. Run node --test tests/weather.test.cjs for the Node-RED transform and heartbeat. Keep the separate WeeWX live feed independent of archives.

- Dashboard recovery status uses `js/roofRecovery.mjs` and the controller's `close_pending`, `close_result`, and `close_retry_count` topics. A pending or unconfirmed close must not display confirmed closure; limit lights retain actual signals. Recovery presentation never publishes commands or changes interlocks. Tests: `node --test tests/roofRecovery.test.mjs tests/roofMotion.test.mjs`.

- Shared panels use delicate HUD frames in `css/app.css`: low-contrast one-pixel borders, 16px L-shaped corner brackets, and restrained cyan glow in dark mode. Corner brackets follow sensor panel status tones; preserve Light/Dark/System preferences and keep decorative frames pointer-transparent. HUD overlays extend by the 1px border width; keep panel overflow visible and isolate its stacking context, clipping only the body content. Never clip the panel itself (including mobile camera overrides), which hides the corner strokes in some browsers.

- Tailwind CSS (via CDN) is used for styling across the site. Prefer Tailwind utility classes and avoid other CSS frameworks.
- Record any additional project decisions or conventions in this file.
- Font Awesome (via CDN) is used for interface icons across the site.
- No automated tests are configured; run `npm test` to confirm.
- Removed obsolete `cold.html` panel.
- Removed legacy PHP and HTML files (e.g. `script.php`, `manualjob.php`, `recipies.html`, `api.php.old`, `getvaluestatus.php.old`, `index.php.old`, `index2.php`, `base.css`).
- Navigation links now live in a Tailwind-styled sidebar instead of a top bar.
- Main header includes a telescope icon linking back to the home screen.
- Toggle controls should use Tailwind switch-style buttons with a sliding knob.
- Main layout uses a full-height flex container with a sticky sidebar and wider grid spacing.

- Sidebar collapses into a hamburger menu on small screens so mobile users can access controls.
- MQTT connection status indicator sits at the bottom of the sidebar.

- Sensor data uses Highcharts solid gauges with Tailwind indicators; the SkyCam image sits in its own card.
- Sensor values are rounded to at most one decimal place before display.

- Sensors include red/green status dots driven by per-sensor thresholds configurable in settings.

- Sensors may specify InfluxDB `influxMeasurement` and `influxField` values in settings to enable historical data charts. When present, the sensor card displays a history icon linking to `history.html`.
- Global InfluxDB connection settings (host, organization, bucket) are editable in settings and returned via `get_config.php`.
- InfluxDB queries must use `POST` requests to `/api/v2/query` with `Content-Type: application/vnd.flux` and `Accept: application/csv` headers.
- InfluxDB host settings should be saved as a full base URL including scheme and port (for example, `http://influxdb:8086`).

- When all sensors indicate green, the sensors card shows a green border.

- Roof limit indicators show phrases like "Roof is open"/"Roof isn't open" and "Roof is closed"/"Roof isn't closed" based on switch state.

- Sensors now allow selecting if green status triggers when the value is above or below the threshold via a dropdown in settings.
- Graphs use a single Highcharts line chart with one series per sensor instead of individual bullet charts.
- Line chart gives each sensor its own Y axis and uses dotted segments when values fall outside the green threshold.
- Line charts display each sensor's unit in Y-axis titles and tooltips.

- Use `js/mqttClient.js` for all MQTT connections instead of direct library calls.
- Highcharts solid gauges require `highcharts-more.js` and are placed inside Tailwind card wrappers.
- Main page background uses a subtle top-to-bottom gray gradient.

- SkyCam image sits in a bottom card section.
- SkyCam image loads from an MQTT topic configured in settings (`MQTT_SKYCAM_TOPIC`).
- MQTT helper now emits `status` events (`connecting`, `connected`, `disconnected`, `reconnecting`, `error`) and uses exponential backoff reconnects up to 30s.
- MQTT helper now treats broker `offline` events the same as `close`, ensuring reconnection when the connection drops silently.
- MQTT helper's `error` handler forces a client close to trigger reconnection, calling `handleDisconnect` directly if already closed.
- MQTT topics should be derived from DOM elements with `data-topic`; flag topics without UI colour changes using `data-static`.
- MQTT connection settings now load from a SQLite `config.db` via `js/mqttConfig.js` fetching `/get_config.php`.
- A `settings.html` page allows editing these values and persists them through `/save_config.php`.
- Client-side config fetches should use absolute paths (e.g. `/get_config.php`) to ensure correct resolution from nested directories.

- Configuration endpoints respond with JSON and proper `Content-Type` headers; client pages should surface server error messages.
- Database migrations should verify column existence using `PRAGMA table_info` before attempting schema alterations.

- Sidebar includes a theme selector (Light/Dark/System) storing preference in `localStorage`. The `dark` class on `<html>` follows the selected theme, with `System` using `prefers-color-scheme`.
- Interactive elements like buttons and form inputs should provide matching `dark:` variants for colors and borders.
- Auxiliary switches on the dashboard are driven by the settings `switches` list and render in their own section below the primary roof relay switches.
- Switch settings now include separate `commandPath` and `statusPath` topics to support multi-topic MQTT control.
- RoRo roof controller scripts live in `scripts/roof/`, and the Node-RED flow export is stored at `nodered/flows/roof-api.json`.
- The roof API accepts a `fault_clear` action; the disconnect script triggers it after disconnect.
- Hue devices in Node-RED publish to MQTT status topics under `Observatory/hue/<device>/status` and accept commands at `Observatory/hue/<device>/command`.
- Auxiliary switches use a single command topic (1/0 payloads) alongside a status topic (1/0).
- History page includes a Debug details panel that can be auto-opened with `?debug=1` to surface InfluxDB configuration and query diagnostics.
- History charts overlay the previous period as a dotted comparison series aligned to the current range.
- Added `scripts/roof/startup.sh` and `scripts/roof/shutdown.sh` to publish MQTT relay commands for 12V power, dew heater power, and mount/focus power, configurable via environment variables.

- The dashboard uses a fixed modern-operations grid at desktop viewports of 1366x768 or larger; smaller screens use a stacked scrolling layout.
- Desktop navigation uses a compact icon rail populated by configurable quick links.
- Light, dark, and system modes are managed by `js/theme.js`; do not add page-specific theme persistence logic.
- Shared control-dashboard colors, panels, status chips, inputs, and responsive layout rules live in `css/app.css`.
- Roof controller topics derive from the configurable `roofController.baseTopic`; the standard `roof-esp` command/state suffixes remain fixed.
- Built-in roof relays and auxiliary switches render together in the Devices panel, six per page. Sensors render eight per page.
- Live Trends and SkyCam panels support an in-page maximize overlay and must reflow correctly when restored.
- Live Trends renders Highcharts spline series, retaining session-wide readings, per-sensor axes, and threshold dash patterns.
- SkyCam, keogram and camera feed surrounds, loading states, video letterboxing and overlay labels use shared theme colour tokens; avoid hard-coded black backgrounds. Theme selection stays in `js/theme.js`.
- Configuration tests may override the SQLite location with `ROOF_CONFIG_DB_PATH`; production continues to default to `/var/www/data/config.db`.
- Open and Close roof commands require the controller `relay3` 12V state topic to report `1`; otherwise the dashboard blocks publication and shows the power interlock dialog.
- The horizontal SVG roof diagram uses motor telemetry and `roofController.openSeconds` / `closeSeconds` (30-second defaults, 1–900 seconds) for estimated travel. Limit lights use actual limit topics, never elapsed time. Stop, fault, unavailable telemetry, or conflicting signals pause estimation; diagram state never authorizes commands. Durations persist in SQLite settings without changing controller motor timeouts.
- Focused roof diagram/configuration tests run with `node --test tests/*.test.mjs` (configuration tests require `php-cgi`); there is still no npm test script.
- Dashboard camera layout: compact roof controls and devices share the left column; TC70 and SkyCam are side by side above a four-column sensor strip, trends, and keogram. Device page capacity adapts to available desktop height (up to 12); mobile uses six. TC70 playback uses a shared server-side HLS bridge and `/camera.php`; credentials live only in `~/.config/roof-camera/account.json` on data. Never include credentials in client configuration or Git. Camera visibility is controlled by `dashboard.showCamera`.
- Observatory visual system: shared color, radius, typography and motion tokens live in `css/app.css`; `assets/celestial-grid.svg` is a decorative, non-data coordinate motif. Preserve Light/Dark/System preferences in `js/theme.js`.
- Sensor readings separate monospaced values from smaller units. Threshold status has accessible text as well as color. Shared page headers and numbered panel labels are presentation only.
- Below the fixed desktop breakpoint, tablets/laptops retain paired panels at 760px and above; narrower screens preserve two-column sensor/device grids. Respect reduced-motion preferences for all UI transitions.
- The operations console now prioritizes an eight-sensor conditions section and a full-width keogram; live trends and compact camera previews share the bottom row on desktop. Cameras remain maximizable. Keep panel-visibility combinations and phone/tablet layouts free of overlaps.
- `js/sensorThreshold.mjs` calculates presentation-only distance to the configured green threshold. The centered marker represents favorable margin (green to the right), with fixed span `max(abs(threshold), 1)` in native units and clamped endpoints. Always show the actual distance and threshold alongside it; never label the scale as percent complete or use it to authorize controls. Percentage-unit gaps use percentage points (`pp`). Missing/nonfinite readings or thresholds have no marker.
- Threshold presentation tests run with `node --test tests/sensorThreshold.test.mjs`; equality is green, both threshold directions work with zero/negative limits, and sub-0.1 gaps must not be displayed as zero.
- Observing conditions communicates overall status through its coloured panel border and compact header/top-bar indicators; do not restore the large safe/unsafe banner. The header status retains accessible status text and a tooltip naming affected sensors.
- Night planner is forecast-only and never affects live status or roof authorization. `/forecast.php` retrieves the fixed Metcheck astronomy feed server-side; `lib/forecast/` reuses the Weather repo's sun/twilight and approximate moon calculations. Nights span local sunset to next sunrise and stay on the previous evening's date until sunrise (Europe/London). `FORECAST_RULES` persists per-layer cloud maxima and optional seeing minima; default green requires zero low/middle/high cloud, amber permits up to 40%, seeing is off. Missing layers/hours are unknown and cannot form a best window. Best windows require green sky, astronomical darkness and moon below together. Hourly cache is labelled stale on refresh failure and discarded after six hours; earlier hours are retained for the current night. `ROOF_FORECAST_CACHE_PATH` overrides the temporary cache path. Browser refreshes every five minutes and on returning to the page. Short desktop screens scroll with sticky roof controls and usable chart/camera heights. Tests: `node --test tests/forecast.test.mjs`.
- Sensors support an optional `amber` limit persisted as `sensors.amber_value`. Green is inclusive; amber covers values outside green up to and including amber; beyond amber is red. Amber must be greater than green for `below` and less for `above`. Blank amber preserves legacy green/red behaviour. `js/sensorStatus.mjs` is the shared classification and overall observing-status logic; invalid/missing readings are unknown, and disconnect clears readings until received again. Overall status covers all sensor pages and prioritizes red, then amber; all-green requires every configured sensor to be green and MQTT connected. These indications never publish roof commands or bypass interlocks. Trend patterns are solid for green, short dash for amber, dotted for red, preserving sensor colours. Tests: `node --test tests/sensorStatus.test.mjs tests/sensorThreshold.test.mjs tests/roofConfig.test.mjs`.
- The Night planner marks the current time across all forecast tracks while the displayed night is in progress. The browser clock updates the marker independently of forecast retrieval.
- Roof firmware source lives in `esphome/roof-esp.yaml`; its central controller lambda is maintained in `esphome/roof-control.cpp.inc` and embedded with `python3 esphome/sync_control.py`. Repository YAML uses secret references; keep live credentials and raw backups outside Git. All motor command routes use template switches/scripts over internal, mutually interlocked GPIO relays. A limit overlap stops motion immediately after the existing 10ms input filter; only `BOTH_LIMITS` auto-clears after two seconds of an unchanged, nonconflicting, known limit pattern. Pending closes may resume, with two retries shared with unconfirmed close-limit blips and a 90-second overall deadline; opening requires a fresh command. Endpoints stop their motor immediately and require two seconds of confirmation before completion. Stop/Abort, disable, power-off and reboot cancel pending motion. Relay3 must be on for every start. Permanent timeout/retry-exhaustion/unknown-limit faults require an explicit clear with known, nonconflicting inputs and stopped motors. Diagnostics use MQTT `event`, `last_event`, `close_pending`, `close_retry_count`, and `close_result` beneath the existing base topic. Host simulation tests execute the actual embedded lambda: `python3 -m unittest discover -s tests -p 'test_roof_controller.py' -v` (requires PyYAML and a C++17 compiler).
