# linghud Protocol Specification (v0.1)

[中文](linghud-protocol.md) | English | [日本語](linghud-protocol.ja.md) | [偽中国語](linghud-protocol.pcn.md)

Transport: **AF_UNIX SOCK_STREAM**, socket path `$LINGHUD_SOCKET` or `/run/linghud.sock`.
Permissions: root:linglong, 0660 (`LINGHUD_GROUP` specifies the group name).
Framing: **one JSON object per line** (terminated by `\n`); each request gets one response line.

## Request / Response

Request: `{"id": 1, "method": "<name>", ...params}` (params are flat at the top level).
Response: `{"id":1,"ok":true,"result":{...}}` or `{"id":1,"ok":false,"error":"<msg>"}`.
NaN in numbers is output as JSON `null`.

## Methods

| method | Parameters | Returns |
|---|---|---|
| `deps.get` | — | `{"deps":[{"id","kind","required","satisfied","features","detail"}...]}` |
| `sensors.get` | — | `sensors` object |
| `settings.get` | — | `{tcp:{enabled,port,scope,listening,bound}, notify:{connect,action}, vdisplay:{sync_hotplug,auto_headless}, hud:{enabled,suppress_menu}}` (scope: `lan`\|`loopback`\|`usb4`) |
| `settings.set` | `tcp_enabled`?, `tcp_port`(1024-65535)?, `tcp_scope`?, `notify_connect`?, `notify_action`?, `vdisplay_sync_hotplug`?, `vdisplay_auto_headless`?, `hud_enabled`?, `hud_suppress_menu`? | `{"ok":true}` (TCP changes re-bind the listener immediately; stored in the state file) |
| `state.get` | — | `{mode, style, sensors, fan{manual,percent,rpm}, tdp{available,stapm_mw,fast_mw,slow_mw}, policy{last_apply_rc,last_apply_age_ms}}` |
| `fan.set` | `enable`(bool), `percent`(0-100, required when enable is true) | `{"ok":true}` |
| `led.set` | `index`(1|2), `on`(bool) | `{"ok":true}` |
| `touchpad.set` | `enabled`(bool) | `{"ok":true}` |
| `tdp.get` | — | `{stapm_mw, fast_mw, slow_mw}` |
| `tdp.set` | `stapm_mw`,`fast_mw`,`slow_mw` | `{"ok":true}` |
| `mode.get` | — | `{mode, style}` |
| `mode.set` | `mode` ∈ `smart\|manual\|system` | `{"ok":true}` (also apply_policy + save) |
| `style.set` | `style` ∈ `performance\|battery\|quiet` | `{"ok":true}` (also apply_policy + save) |
| `profiles.get` | — | `{perf:[stapm,fast,slow,fan,temp_limit], battery:[...], quiet:[...], perf_dc:[...], battery_dc:[...], quiet_dc:[...], manual:[...]}` (`*_dc` are on-battery profiles) |
| `profile.set` | `which` ∈ perf\|battery\|quiet\|perf_dc\|battery_dc\|quiet_dc\|manual + any of the fields `stapm_mw`/`fast_mw`/`slow_mw`/`fan_percent`/`temp_limit` | `{"ok":true}` (saves) |
| `policy.apply` | — | `{"rc":0,"error":"ok"}` |
| `vdisplay.get` | — | `{active,desired,auto,phys_connected,other_enabled,sync_hotplug,auto_headless,headless_checked}` (`active` = the desktop has the Virtual-1 output enabled; `desired` = the user's requested switch; `auto` = enabled automatically at start because no physical display was present) |
| `vdisplay.set` | `enable`(bool) | `{"ok":true}` (disabling first asks the desktop to turn off the Virtual-1 output; with no other enabled output it returns `blocked` — connect a display first; the user's `desired` switch is kept even when blocked; failing to unload the vkms module is not an error) |
| `castout.get` | — | `{state,peers,scanning,error}` (`state` ∈ `stopped\|scanning\|peers\|connecting\|negotiating\|streaming\|ready\|error`) |
| `castout.peers` | — | `[{mac,name,wfd}...]` (P2P peers; `wfd` ≈ the peer carries a WFD IE) |
| `castout.scan.start` | — | `{"ok":true}` (starts a dedicated wpa_supplicant and runs `P2P_FIND`; returns `resource busy` while the input cast is not stopped) |
| `castout.scan.stop` | — | `{"ok":true}` (stops the scan and gives wlan0 back to NetworkManager) |
| `castout.connect` | `mac` | `{"ok":true}` (async: P2P_CONNECT pbc → wait for P2P-GROUP-STARTED → DHCP → RTSP negotiation; state moves connecting/negotiating → ready/streaming (after RTSP succeeds, RTP streaming starts automatically if the sink gave an RTP port; the current video source is a test pattern; see `castout.get.error` on failure) |
| `castout.disconnect` | — | `{"ok":true}` (stops the connect worker and wpa_supplicant, gives wlan0 back to NetworkManager, state → stopped) |
| `hotspot.get` | — | `{"active":bool}` |
| `hotspot.start` | `ifname`, `ssid`, optional `psk` | `{"ok":true}` (nmcli creates the AP connection linglong-hotspot) |
| `hotspot.stop` | — | `{"ok":true}` |
| `calibrate.start` | `step_ms`(default 20000), `steps`(comma-separated list of mW, default `10000,15000,20000,25000,30000,35000`), `source` ∈ `ac\|dc` (must match the current power source), `styles`(comma-separated `perf,battery,quiet`, all by default) | `{"started":true,"steps":N,"step_ms":M,"phase":"cool"}` |
| `calibrate.status` | — | `{running, pending, source, styles, step_index, steps, phase(cool\|run\|), paused, pause_reason, cool_temp_c, cool_elapsed_ms, cool_tdp_rc, cool_fan_rc, current_tdp_mw, pending_tdp{perf,battery,quiet}, results[{tdp_mw,max_temp_c,avg_temp_c,avg_fan_rpm,avg_power_w,cool_start_c,cool_end_c,cool_ok}]}` |
| `calibrate.cancel` | — | `{"ok":true}` (stops calibration, restores automatic fan and re-applies the policy) |
| `calibrate.apply` | — | `{"ok":true}` (writes the pending results into the three style profiles for the corresponding power source and saves) |
| `calibrate.discard` | — | `{"ok":true}` (discards pending results) |
| `power.probe` | `source` ∈ `ac\|dc` (must match the current power source) | `{"started":true,"source":"ac","hi_set_mw":50000,"lo_set_mw":4000}` (async, about 7 seconds; after measuring, restores the original TDP/fan and writes `pcap_*` to state) |
| `power.probe.status` | — | `{running, ok, error, source, hi_set_mw, hi_actual_mw, lo_set_mw, lo_actual_mw, ac{probed,min_mw,max_mw}, dc{...}, default_dc_cap_mw}` |
| `gpu.get` | — | `{current_profile, mode, profiles[{id,pl,gtt_pages,auto_apply,verified,custom}], state{performance_level,vram_total_bytes,gtt_total_bytes,ttm_pages_limit,gpu_temp_c}, verify{running,ok,profile,error,gpu_temp_c}}` |
| `gpu.set` | `profile` ∈ perf\|battery\|quiet\|perf_dc\|battery_dc\|quiet_dc\|manual; optional `pl`(0=auto,1=high,2=low), `gtt_pages`, `auto_apply` | `{"ok":true}` (changing pl/gtt clears verified and auto_apply; `auto_apply=true` requires verified=true) |
| `gpu.apply` | `profile` | `{"ok":true}` (writes the amdgpu performance level and `/sys/module/ttm/parameters/pages_limit`) |
| `gpu.verify` | `profile` | `{"started":true,"profile":"..."}` (applies the configuration + ffmpeg VAAPI load for 4.5s + read-back check; on success that profile has verified=1) |
| `gpu.verify.status` | — | `{running, ok, profile, error, gpu_temp_c}` |
| `sensors.subscribe` | `interval_ms`(≥100, default 1000) | `{"subscribed":true,"interval_ms":N}`; afterwards it continuously pushes `{"event":"sensors","data":{...}}` |
| `sensors.unsubscribe` | — | `{"ok":true}` |
| `assistant.apply` | `args` (llama-server argv array; each entry <=511 bytes, no newlines) | `{"ok":true}` (writes `/var/lib/linghu/assistant/args` and runs `systemctl restart linghu-assistant`; success is not readiness) |
| `assistant.get` | — | `{configured, declared, active, pid, args, declared_args, running_args}` (`args` = runtime args file, `declared_args` = declarative default `/etc/linghu/assistant/args`; `running_args` = `/proc/<MainPID>/cmdline` readback) |
| `assistant.reset` | — | `{"ok":true}` (delete `/var/lib/linghu/assistant/args` and restart: falls back to the declarative default or the `--models-preset` router mode) |
| `shutdown` | — | `{"ok":true}` (exit; for testing) |

### sensors Object

`cpu_temp_c`, `gpu_temp_c`, `cpu_power_w`, `gpu_power_w`, `cpu_usage_pct`, `gpu_usage_pct`,
`fan_rpm` (-1 means unavailable), `ac_online`, `battery_current_a`, `battery_pct`.
`cpu_freq_mhz`, `gpu_freq_mhz`, `cpu_voltage_v`, `cpu_current_a`, `gpu_voltage_v`, `gpu_current_a`,
`battery_voltage_v`, `battery_power_w` (`null` when unavailable).
`zram_enabled`, `zram_total_bytes`, `zram_orig_bytes`, `zram_compr_bytes`, `zram_mem_bytes` (`null` when disabled).

## Policy

- State file: `$LINGHUD_STATE` or `/var/lib/linghud/state` (`mode`, `style`, AC/battery profiles for the three styles + manual)
- Calibration session file: `<state file>.calib` (active/source/styles/step_ms/n/idx/steps/per-step results/pending profiles). Automatically restored on startup after a process restart/power loss: an in-progress calibration cools down again and then resumes the current step; pending results are kept for saving/discarding.
- `mode = smart`: applies the profile selected by `style` (TDP + fan); `manual`: uses the manual profile; `system`: writes nothing
- Non-`system` modes re-apply every 5s (to prevent desktop environment overrides); **applying is skipped while calibration is running**, and `mode.set`/`style.set`/`policy.apply` return an error during calibration
- Before testing each calibration step, the daemon enters a cool-down phase: stop the load, minimum TDP (6W×3) + fan 100%, wait until it drops to ≤45℃ and ≥8s, or ≥15s with a drop of <0.3℃ over the last 10s (considered bottomed out), or the 180s cap (that step gets `cool_ok=false`), then apply that step's TDP + automatic fan and start measuring; if the power source does not match `source`, it pauses (stops the load, automatic fan) and, once matching, cools down again and resumes
- GPU tuning: state `gpu_<profile>=pl,gtt_pages,auto_apply,verified` (7 profiles); once `gpu.verify` passes, that profile records verified; `apply_policy` does not write the GPU automatically; `gpu_auto_tick` (throttled to 2s) applies when the current profile changes (including the first round after boot) and that profile has `auto_apply && verified`; UMA is read-only.
- Power capability: `power.probe` measures, under the current power source, the "set → actual" of a high level (AC 50W / DC 30W) and a low level (AC 4W / DC 3W) (3s warm-up, then stable sampling), infers the upper/lower limits and writes them to state (`pcap_ac`/`pcap_dc` = `min,max,probed`); the `calibrate.start` ladder is clamped to that power source's measured upper limit (DC defaults to 20W when not probed; AC is not clamped when not probed), and `calibrate.status` carries `cap_mw`; probing and calibration are mutually exclusive, and `mode.set`/`style.set`/`policy.apply` are rejected while calibration/probing is in progress
- `$LINGHUD_DRYRUN=1`: does not touch hardware (for testing)


## Fn Key Daemon (added 2026-12-27)

At startup, linghud uses `ll_events_open()` to open the AT keyboard evdev, listens for MSC_SCAN `0x81..0x88` (Fn+F1..F8), and performs actions:

| Scancode | Key | Action |
|---|---|---|
| 0x81 | Fn+F1 | Records `action:window_toggle`; the Linghu Qt app polls for a new `at_ms` and then shows/hides the window |
| 0x82 | Fn+F2 | Toggles the Wi-Fi hotspot on/off (reuses the parameters from the last successful `hotspot.start`; reports failure if not configured) |
| 0x83 | Fn+F3 | Connects to `/run/linghu-btkbd.sock`: state off→start, listening/connected→stop |
| 0x84 | Fn+F4 | Toggles the virtual display (`ll_vdisplay_get_state` → `ll_vdisplay_set(!active)`) |
| 0x85 | Fn+F5 | Quiet profile: mode=smart + style=quiet, applies policy |
| 0x86 | Fn+F6 | Smart profile: mode=smart + style=performance, applies policy |
| 0x87 | Fn+F7 | Expert profile: mode=manual, applies policy |
| 0x88 | Fn+F8 | Toggles touchpad enablement |
| 0xF1/0xF2/0xF4/0xF5 | L1..L4 | Not handled for now (combo keys require user configuration) |

Methods:
- `events.get` → `{"enabled":bool,"available":bool,"last":{"key":"F6","action":"mode","ok":true,"msg":"智能档","at_ms":<monotonic milliseconds>}}` (`state.get` also includes `hotkeys` with the same structure)
- `events.set {"enabled":bool}` → enables/disables the daemon (after disabling, keys no longer trigger actions)
- `events.simulate {"scan":134}` → for testing: directly performs the action for that scancode (0x81..0x88)
- `touchpad.get` → `{"enabled":bool}`
- `btkeyboard.get` → proxies the status of `/run/linghu-btkbd.sock` (`{"state":"off|listening|connected",...}`); returns an error if the service is not running
- `btkeyboard.set {"enable":bool}` → proxies start/stop

Hotspot parameters (ifname/ssid/psk) are written to the state file (`hs_if/hs_ssid/hs_psk`) after a successful `hotspot.start`, for Fn+F2 to reuse.
