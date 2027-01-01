# linghud 規約規範（v0.1）

[中文](linghud-protocol.md) | [English](linghud-protocol.en.md) | [日本語](linghud-protocol.ja.md) | 偽中国語

伝送：**AF_UNIX SOCK_STREAM**、socket 路径 `$LINGHUD_SOCKET` 或 `/run/linghud.sock`。
権限：root:linglong、0660（`LINGHUD_GROUP` 組名 指定）。
枠組：**一行 一 JSON object**（`\n` 末尾）、各 請求 一 応答行 取得。

## 請求 / 応答

請求：`{"id": 1, "method": "<name>", ...params}`（params 直接 最上層 展開）。
応答：`{"id":1,"ok":true,"result":{...}}` 或 `{"id":1,"ok":false,"error":"<msg>"}`。
数字 中 之 NaN JSON `null` 出力。

## 方法

| method | 引数 | 返却 |
|---|---|---|
| `deps.get` | — | `{"deps":[{"id","kind","required","satisfied","features","detail"}...]}` |
| `sensors.get` | — | `sensors` object |
| `settings.get` | — | `{tcp:{enabled,port,scope,listening,bound}, notify:{connect,action}, vdisplay:{sync_hotplug,auto_headless}, hud:{enabled,suppress_menu}}`（scope：`lan`\|`loopback`\|`usb4`） |
| `settings.set` | `tcp_enabled`?, `tcp_port`(1024-65535)?, `tcp_scope`?, `notify_connect`?, `notify_action`?, `vdisplay_sync_hotplug`?, `vdisplay_auto_headless`?, `hud_enabled`?, `hud_suppress_menu`? | `{"ok":true}`（TCP 變更即時再標、state 檔案保存） |
| `state.get` | — | `{mode, style, sensors, fan{manual,percent,rpm}, tdp{available,stapm_mw,fast_mw,slow_mw}, policy{last_apply_rc,last_apply_age_ms}}` |
| `fan.set` | `enable`(bool)、`percent`(0-100、enable 時 必須) | `{"ok":true}` |
| `led.set` | `index`(1\|2)、`on`(bool) | `{"ok":true}` |
| `touchpad.set` | `enabled`(bool) | `{"ok":true}` |
| `tdp.get` | — | `{stapm_mw, fast_mw, slow_mw}` |
| `tdp.set` | `stapm_mw`,`fast_mw`,`slow_mw` | `{"ok":true}` |
| `mode.get` | — | `{mode, style}` |
| `mode.set` | `mode` ∈ `smart\|manual\|system` | `{"ok":true}`（並 apply_policy + 保存） |
| `style.set` | `style` ∈ `performance\|battery\|quiet` | `{"ok":true}`（並 apply_policy + 保存） |
| `profiles.get` | — | `{perf:[stapm,fast,slow,fan,temp_limit], battery:[...], quiet:[...], perf_dc:[...], battery_dc:[...], quiet_dc:[...], manual:[...]}`（`*_dc` 離電 profile） |
| `profile.set` | `which` ∈ perf\|battery\|quiet\|perf_dc\|battery_dc\|quiet_dc\|manual + 任意 項目 `stapm_mw`/`fast_mw`/`slow_mw`/`fan_percent`/`temp_limit` | `{"ok":true}`（保存） |
| `policy.apply` | — | `{"rc":0,"error":"ok"}` |
| `vdisplay.get` | — | `{active,desired,auto,phys_connected,other_enabled,sync_hotplug,auto_headless,headless_checked}`（`active`=桌面実際 Virtual-1 有效化、`desired`=用户希望開關、`auto`=起動時物理顯示器無 自動有效化） |
| `vdisplay.set` | `enable`(bool) | `{"ok":true}`（無效化時先求桌面無效 Virtual-1 出力。他無有效輸出時返 `blocked`——先接顯示器。`desired` 即使 blocked 亦保持。vkms 模組外不能亦非錯誤） |
| `castout.get` | — | `{state,peers,scanning,error}`（`state` ∈ `stopped\|scanning\|peers\|connecting\|negotiating\|streaming\|ready\|error`） |
| `castout.peers` | — | `[{mac,name,wfd}...]`（P2P 対端。`wfd`=WFD IE 持） |
| `castout.scan.start` | — | `{"ok":true}`（専用 wpa_supplicant 起動、`P2P_FIND`。入力 cast 非 stopped 時 `resource busy` 返） |
| `castout.scan.stop` | — | `{"ok":true}`（検索停止、wlan0 返 NetworkManager） |
| `castout.connect` | `mac` | `{"ok":true}`（非同期：P2P_CONNECT pbc → P2P-GROUP-STARTED 待 → DHCP → RTSP 交渉。状態 connecting/negotiating → ready/streaming（RTSP 成功後 sink RTP 端口 返時 自動配信開始。現在 映像源 試験図案。失敗 `castout.get.error`） |
| `castout.disconnect` | — | `{"ok":true}`（接続 worker 与 wpa 停止、wlan0 返 NetworkManager。状態 → stopped） |
| `hotspot.get` | — | `{"active":bool}` |
| `hotspot.start` | `ifname`、`ssid`、任意 `psk` | `{"ok":true}`（nmcli AP 接続 linglong-hotspot 作成） |
| `hotspot.stop` | — | `{"ok":true}` |
| `calibrate.start` | `step_ms`(既定 20000)、`steps`(逗号区切 mW 一覧、既定 `10000,15000,20000,25000,30000,35000`)、`source` ∈ `ac\|dc`（現在 給電 與 一致 必須）、`styles`（逗号区切 `perf,battery,quiet`、既定 全部） | `{"started":true,"steps":N,"step_ms":M,"phase":"cool"}` |
| `calibrate.status` | — | `{running, pending, source, styles, step_index, steps, phase(cool\|run\|), paused, pause_reason, cool_temp_c, cool_elapsed_ms, cool_tdp_rc, cool_fan_rc, current_tdp_mw, pending_tdp{perf,battery,quiet}, results[{tdp_mw,max_temp_c,avg_temp_c,avg_fan_rpm,avg_power_w,cool_start_c,cool_end_c,cool_ok}]}` |
| `calibrate.cancel` | — | `{"ok":true}`（校准 停止、自動風扇 復帰、策略 再適用） |
| `calibrate.apply` | — | `{"ok":true}`（確認待 結果 対応 給電 之 三風格 profile 書込 保存） |
| `calibrate.discard` | — | `{"ok":true}`（確認待 結果 破棄） |
| `power.probe` | `source` ∈ `ac\|dc`（現在 給電 與 一致 必須） | `{"started":true,"source":"ac","hi_set_mw":50000,"lo_set_mw":4000}`（非同期、約 7 秒；測定後 元 TDP/風扇 復帰、state 之 `pcap_*` 書込） |
| `power.probe.status` | — | `{running, ok, error, source, hi_set_mw, hi_actual_mw, lo_set_mw, lo_actual_mw, ac{probed,min_mw,max_mw}, dc{...}, default_dc_cap_mw}` |
| `gpu.get` | — | `{current_profile, mode, profiles[{id,pl,gtt_pages,auto_apply,verified,custom}], state{performance_level,vram_total_bytes,gtt_total_bytes,ttm_pages_limit,gpu_temp_c}, verify{running,ok,profile,error,gpu_temp_c}}` |
| `gpu.set` | `profile` ∈ perf\|battery\|quiet\|perf_dc\|battery_dc\|quiet_dc\|manual；任意 `pl`(0=auto,1=high,2=low)、`gtt_pages`、`auto_apply` | `{"ok":true}`（pl/gtt 変更 時 verified 與 auto_apply 消去；`auto_apply=true` 為 verified=true 必要） |
| `gpu.apply` | `profile` | `{"ok":true}`（amdgpu performance level 與 `/sys/module/ttm/parameters/pages_limit` 書込） |
| `gpu.verify` | `profile` | `{"started":true,"profile":"..."}`（設定 適用 + ffmpeg VAAPI 負荷 4.5s + 読戻 検証；成功後 該 profile verified=1） |
| `gpu.verify.status` | — | `{running, ok, profile, error, gpu_temp_c}` |
| `sensors.subscribe` | `interval_ms`(≥100、既定 1000) | `{"subscribed":true,"interval_ms":N}`；以後 継続的 `{"event":"sensors","data":{...}}` 推送 |
| `sensors.unsubscribe` | — | `{"ok":true}` |
| `assistant.apply` | `args`（llama-server argv 配列；各項 ≤511 byte、改行 無） | `{"ok":true}`（`/var/lib/linghu/assistant/args` 書込＋`systemctl restart linghu-assistant` 実行；成功＝準備完了 非） |
| `assistant.get` | — | `{configured, declared, active, pid, args, declared_args, running_args}`（`args`＝実行時引数 書類、`declared_args`＝宣言的既定 `/etc/linghu/assistant/args`；`running_args`＝`/proc/<MainPID>/cmdline` 再読込） |
| `assistant.reset` | — | `{"ok":true}`（`/var/lib/linghu/assistant/args` 削除 再起動：宣言的既定 或 `--models-preset` router 模式 戻） |
| `shutdown` | — | `{"ok":true}`（終了；測試用） |

### sensors object

`cpu_temp_c`, `gpu_temp_c`, `cpu_power_w`, `gpu_power_w`, `cpu_usage_pct`, `gpu_usage_pct`,
`fan_rpm`（-1 使用不可）, `ac_online`, `battery_current_a`, `battery_pct`。
`cpu_freq_mhz`, `gpu_freq_mhz`, `cpu_voltage_v`, `cpu_current_a`, `gpu_voltage_v`, `gpu_current_a`,
`battery_voltage_v`, `battery_power_w`（讀不能則 `null`）。
`zram_enabled`, `zram_total_bytes`, `zram_orig_bytes`, `zram_compr_bytes`, `zram_mem_bytes`（未啟用時 `null`）。

## 策略

- 状態 file：`$LINGHUD_STATE` 或 `/var/lib/linghud/state`（`mode`、`style`、給電/離電 三風格 profile + manual）
- 校准 会期 file：`<状態 file>.calib`（active/source/styles/step_ms/n/idx/steps/各段結果/pending profiles）。工程 再起動/掉電 後 起動時 自動復帰：進行中 校准 再降温 後 現在 段 継続、確認待 結果 保存/破棄 用 保留。
- `mode = smart`：`style` 対応 profile 選択 適用（TDP + 風扇）；`manual`：manual profile 使用；`system`：書込 不
- 非 `system` 模式 5s 毎 再適用（机上環境 上書 防止）；**校准 実行中 適用 跳過**、且 `mode.set`/`style.set`/`policy.apply` 校准 中 誤謬 返却
- 校准 各段 測試 前 先 降温段階 進入：負荷 停止、最低 TDP (6W×3) + 風扇 100%、≤45℃ 且 ≥8s 到達、或 ≥15s 且 最近 10s 降幅 <0.3℃（到底 視為）、或 180s 上限（該段 `cool_ok=false`）、然後 該段 TDP + 自動風扇 適用、測定 開始；給電 與 `source` 不一致 時 一時停止（負荷 停止、自動風扇）、一致 後 再降温 継続実行
- iGPU 調整：state `gpu_<profile>=pl,gtt_pages,auto_apply,verified`（7 profile）；`gpu.verify` 通過後 該 profile verified 記録；`apply_policy` 自動 GPU 書込 不、`gpu_auto_tick`（2s 節流）現在 profile 変化（起動 初回 含）且 該 profile `auto_apply && verified` 時 適用；UMA 読取専用。
- 功耗能力：`power.probe` 現在 給電 下 高段（AC 50W / DC 30W）與 低段（AC 4W / DC 3W）之「設定→実際」（暖機 3s 後 安定 試料 取得）、上限/下限 推定 state 書込（`pcap_ac`/`pcap_dc` = `min,max,probed`）；`calibrate.start` 之 階段 該 給電 之 実測上限 頭打（DC 未探測 既定 20W；AC 未探測 頭打 無）、`calibrate.status` `cap_mw` 含；探測 與 校准 排他、校准/探測 進行中 `mode.set`/`style.set`/`policy.apply` 拒否
- `$LINGHUD_DRYRUN=1`：硬体 不触（測試用）


## Fn 鍵 守護（2026-12-27 追加）

linghud 起動時 `ll_events_open()` 以 AT 鍵盤 evdev 開、MSC_SCAN `0x81..0x88`（Fn+F1..F8）監視、動作 実行：

| 走査 code | 鍵 | 動作 |
|---|---|---|
| 0x81 | Fn+F1 | 記録 `action:window_toggle`、玲狐 Qt app 新 `at_ms` 巡回後 窓 表示/非表示 切替 |
| 0x82 | Fn+F2 | Wi-Fi 熱点 開始/停止 切替（前回 `hotspot.start` 成功 引数 再利用；未設定 場合 失敗 報告）|
| 0x83 | Fn+F3 | `/run/linghu-btkbd.sock` 接続：状態 off→start、listening/connected→stop |
| 0x84 | Fn+F4 | 仮想屏幕 切替（`ll_vdisplay_get_state` → `ll_vdisplay_set(!active)`）|
| 0x85 | Fn+F5 | 静音段：mode=smart + style=quiet、策略 適用 |
| 0x86 | Fn+F6 | 智能段：mode=smart + style=performance、策略 適用 |
| 0x87 | Fn+F7 | 専門段：mode=manual、策略 適用 |
| 0x88 | Fn+F8 | touchpad 有効 切替 |
| 0xF1/0xF2/0xF4/0xF5 | L1..L4 | 暫 処理 不（組合鍵 利用者 設定 必要） |

方法：
- `events.get` → `{"enabled":bool,"available":bool,"last":{"key":"F6","action":"mode","ok":true,"msg":"智能档","at_ms":<単調毫秒>}}`（`state.get` 亦 `hotkeys` 同構造 含）
- `events.set {"enabled":bool}` → 守護 有効/無効（無効後 押鍵 動作 不再 発動）
- `events.simulate {"scan":134}` → 測試用：該 走査 code 対応 動作 直接 実行（0x81..0x88）
- `touchpad.get` → `{"enabled":bool}`
- `btkeyboard.get` → `/run/linghu-btkbd.sock` 之 status 代理（`{"state":"off|listening|connected",...}`）；服務 未実行 場合 誤謬 返却
- `btkeyboard.set {"enable":bool}` → start/stop 代理

熱点 引数（ifname/ssid/psk）`hotspot.start` 成功後 state file 書込（`hs_if/hs_ssid/hs_psk`）、Fn+F2 再利用 供。
