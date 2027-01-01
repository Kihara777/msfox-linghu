# linghud プロトコル仕様（v0.1）

[中文](linghud-protocol.md) | [English](linghud-protocol.en.md) | 日本語 | [偽中国語](linghud-protocol.pcn.md)

トランスポート：**AF_UNIX SOCK_STREAM**、ソケットパスは `$LINGHUD_SOCKET` または `/run/linghud.sock`。
権限：root:linglong、0660（`LINGHUD_GROUP` でグループ名を指定）。
フレーミング：**1 行につき 1 つの JSON オブジェクト**（`\n` 終端）、各リクエストに 1 行のレスポンスが返る。

## リクエスト / レスポンス

リクエスト：`{"id": 1, "method": "<name>", ...params}`（params はトップレベルに直接並べる）。
レスポンス：`{"id":1,"ok":true,"result":{...}}` または `{"id":1,"ok":false,"error":"<msg>"}`。
数値中の NaN は JSON `null` として出力される。

## メソッド

| method | パラメータ | 戻り値 |
|---|---|---|
| `deps.get` | — | `{"deps":[{"id","kind","required","satisfied","features","detail"}...]}` |
| `sensors.get` | — | `sensors` オブジェクト |
| `settings.get` | — | `{tcp:{enabled,port,scope,listening,bound}, notify:{connect,action}, vdisplay:{sync_hotplug,auto_headless}, hud:{enabled,suppress_menu}}`（scope：`lan`\|`loopback`\|`usb4`） |
| `settings.set` | `tcp_enabled`?, `tcp_port`(1024-65535)?, `tcp_scope`?, `notify_connect`?, `notify_action`?, `vdisplay_sync_hotplug`?, `vdisplay_auto_headless`?, `hud_enabled`?, `hud_suppress_menu`? | `{"ok":true}`（TCP の変更は即時にリスンを張り直す。state ファイルに保存） |
| `state.get` | — | `{mode, style, sensors, fan{manual,percent,rpm}, tdp{available,stapm_mw,fast_mw,slow_mw}, policy{last_apply_rc,last_apply_age_ms}}` |
| `fan.set` | `enable`(bool), `percent`(0-100, `enable` 時は必須) | `{"ok":true}` |
| `led.set` | `index`(1\|2), `on`(bool) | `{"ok":true}` |
| `touchpad.set` | `enabled`(bool) | `{"ok":true}` |
| `tdp.get` | — | `{stapm_mw, fast_mw, slow_mw}` |
| `tdp.set` | `stapm_mw`,`fast_mw`,`slow_mw` | `{"ok":true}` |
| `mode.get` | — | `{mode, style}` |
| `mode.set` | `mode` ∈ `smart\|manual\|system` | `{"ok":true}`（apply_policy + 保存も行う） |
| `style.set` | `style` ∈ `performance\|battery\|quiet` | `{"ok":true}`（apply_policy + 保存も行う） |
| `profiles.get` | — | `{perf:[stapm,fast,slow,fan,temp_limit], battery:[...], quiet:[...], perf_dc:[...], battery_dc:[...], quiet_dc:[...], manual:[...]}`（`*_dc` はバッテリー駆動時の profile） |
| `profile.set` | `which` ∈ perf\|battery\|quiet\|perf_dc\|battery_dc\|quiet_dc\|manual + 任意のフィールド `stapm_mw`/`fast_mw`/`slow_mw`/`fan_percent`/`temp_limit` | `{"ok":true}`（保存） |
| `policy.apply` | — | `{"rc":0,"error":"ok"}` |
| `vdisplay.get` | — | `{active,desired,auto,phys_connected,other_enabled,sync_hotplug,auto_headless,headless_checked}`（`active`=デスクトップが Virtual-1 を有効にしているか、`desired`=ユーザーの希望スイッチ、`auto`=起動時に物理ディスプレイが無く自動で有効化） |
| `vdisplay.set` | `enable`(bool) | `{"ok":true}`（無効化時はまずデスクトップに Virtual-1 出力を無効化させる。他に有効な出力が無ければ `blocked` を返す——先にディスプレイを接続。`desired` は blocked でも保持。vkms モジュールを外せなくてもエラーにしない） |
| `castout.get` | — | `{state,peers,scanning,error}`（`state` ∈ `stopped\|scanning\|peers\|connecting\|negotiating\|streaming\|ready\|error`） |
| `castout.peers` | — | `[{mac,name,wfd}...]`（P2P ピア。`wfd`=WFD IE を持っている目安） |
| `castout.scan.start` | — | `{"ok":true}`（専用 wpa_supplicant を起動して `P2P_FIND`。入力 cast が stopped でなければ `resource busy`） |
| `castout.scan.stop` | — | `{"ok":true}`（スキャン停止、wlan0 を NetworkManager に戻す） |
| `castout.connect` | `mac` | `{"ok":true}`（非同期：P2P_CONNECT pbc → P2P-GROUP-STARTED 待ち → DHCP → RTSP 交渉。状態は connecting/negotiating → ready/streaming（RTSP 成功後に sink が RTP ポートを返せば自動で配信開始。現在の映像ソースはテストパターン。失敗は `castout.get.error`） |
| `castout.disconnect` | — | `{"ok":true}`（接続ワーカーと wpa を止め、wlan0 を NetworkManager に戻す。状態 → stopped） |
| `hotspot.get` | — | `{"active":bool}` |
| `hotspot.start` | `ifname`, `ssid`, 任意で `psk` | `{"ok":true}`（nmcli で AP 接続 linglong-hotspot を作成） |
| `hotspot.stop` | — | `{"ok":true}` |
| `calibrate.start` | `step_ms`(既定 20000), `steps`(カンマ区切りの mW リスト、既定 `10000,15000,20000,25000,30000,35000`), `source` ∈ `ac\|dc`（現在の給電状態と一致していること）, `styles`（カンマ区切りの `perf,battery,quiet`、既定はすべて） | `{"started":true,"steps":N,"step_ms":M,"phase":"cool"}` |
| `calibrate.status` | — | `{running, pending, source, styles, step_index, steps, phase(cool\|run\|), paused, pause_reason, cool_temp_c, cool_elapsed_ms, cool_tdp_rc, cool_fan_rc, current_tdp_mw, pending_tdp{perf,battery,quiet}, results[{tdp_mw,max_temp_c,avg_temp_c,avg_fan_rpm,avg_power_w,cool_start_c,cool_end_c,cool_ok}]}` |
| `calibrate.cancel` | — | `{"ok":true}`（キャリブレーションを停止し、ファンを自動に戻してポリシーを再適用） |
| `calibrate.apply` | — | `{"ok":true}`（保存待ちの結果を該当給電状態の 3 スタイル profile に書き込み保存） |
| `calibrate.discard` | — | `{"ok":true}`（保存待ちの結果を破棄） |
| `power.probe` | `source` ∈ `ac\|dc`（現在の給電状態と一致していること） | `{"started":true,"source":"ac","hi_set_mw":50000,"lo_set_mw":4000}`（非同期、約 7 秒；測定後に元の TDP/ファンを復元し、state の `pcap_*` に書き込む） |
| `power.probe.status` | — | `{running, ok, error, source, hi_set_mw, hi_actual_mw, lo_set_mw, lo_actual_mw, ac{probed,min_mw,max_mw}, dc{...}, default_dc_cap_mw}` |
| `gpu.get` | — | `{current_profile, mode, profiles[{id,pl,gtt_pages,auto_apply,verified,custom}], state{performance_level,vram_total_bytes,gtt_total_bytes,ttm_pages_limit,gpu_temp_c}, verify{running,ok,profile,error,gpu_temp_c}}` |
| `gpu.set` | `profile` ∈ perf\|battery\|quiet\|perf_dc\|battery_dc\|quiet_dc\|manual；任意で `pl`(0=auto,1=high,2=low), `gtt_pages`, `auto_apply` | `{"ok":true}`（pl/gtt を変更すると verified と auto_apply がクリアされる；`auto_apply=true` には verified=true が必要） |
| `gpu.apply` | `profile` | `{"ok":true}`（amdgpu の performance level と `/sys/module/ttm/parameters/pages_limit` を書き込む） |
| `gpu.verify` | `profile` | `{"started":true,"profile":"..."}`（設定を適用 + ffmpeg VAAPI 負荷 4.5s + 読み戻し検証；成功後その profile は verified=1） |
| `gpu.verify.status` | — | `{running, ok, profile, error, gpu_temp_c}` |
| `sensors.subscribe` | `interval_ms`(≥100, 既定 1000) | `{"subscribed":true,"interval_ms":N}`；以降は継続的に `{"event":"sensors","data":{...}}` をプッシュする |
| `sensors.unsubscribe` | — | `{"ok":true}` |
| `assistant.apply` | `args`（llama-server の argv 配列。各項目 511 バイト以下・改行なし） | `{"ok":true}`（`/var/lib/linghu/assistant/args` を書き出し `systemctl restart linghu-assistant` を実行。成功は準備完了を意味しない） |
| `assistant.get` | — | `{configured, declared, active, pid, args, declared_args, running_args}`（`args`＝実行時引数ファイル、`declared_args`＝宣言的既定 `/etc/linghu/assistant/args`；`running_args`＝`/proc/<MainPID>/cmdline` 再読み込み） |
| `assistant.reset` | — | `{"ok":true}`（`/var/lib/linghu/assistant/args` を削除して再起動：宣言的既定または `--models-preset` router モードに戻る） |
| `shutdown` | — | `{"ok":true}`（終了；テスト用） |

### sensors オブジェクト

`cpu_temp_c`, `gpu_temp_c`, `cpu_power_w`, `gpu_power_w`, `cpu_usage_pct`, `gpu_usage_pct`,
`fan_rpm`（-1 は利用不可）, `ac_online`, `battery_current_a`, `battery_pct`。
`cpu_freq_mhz`, `gpu_freq_mhz`, `cpu_voltage_v`, `cpu_current_a`, `gpu_voltage_v`, `gpu_current_a`,
`battery_voltage_v`, `battery_power_w`（取得できなければ `null`）。
`zram_enabled`, `zram_total_bytes`, `zram_orig_bytes`, `zram_compr_bytes`, `zram_mem_bytes`（未有効時は `null`）。

## ポリシー

- 状態ファイル：`$LINGHUD_STATE` または `/var/lib/linghud/state`（`mode`、`style`、AC/バッテリー動作の 3 スタイル profile + manual）
- キャリブレーションセッションファイル：`<状態ファイル>.calib`（active/source/styles/step_ms/n/idx/steps/各段の結果/pending profiles）。プロセス再起動・電源断の後、起動時に自動復元：進行中のキャリブレーションは再冷却してから現在の段を続行し、確認待ちの結果は保存/破棄のために保持される。
- `mode = smart`：`style` に従って profile を選択して適用（TDP + ファン）；`manual`：manual profile を使用；`system`：書き込まない
- `system` 以外のモードは 5 秒ごとに再適用（デスクトップ環境による上書きを防止）；**キャリブレーション実行中は適用をスキップ**し、`mode.set`/`style.set`/`policy.apply` はキャリブレーション中エラーを返す
- キャリブレーションは各段のテスト前に冷却フェーズへ入る：負荷を停止し、最小 TDP (6W×3) + ファン 100% とし、≤45℃ かつ ≥8s に下がるか、≥15s で直近 10s の低下が <0.3℃（底とみなす）、または 180s の上限（その段は `cool_ok=false`）まで待ってから、その段の TDP + 自動ファンを適用して測定を開始する；給電状態が `source` と一致しない場合は一時停止（負荷停止、自動ファン）し、一致したら再冷却して続行する
- GPU チューニング：state の `gpu_<profile>=pl,gtt_pages,auto_apply,verified`（7 個の profile）；`gpu.verify` が通った後、その profile は verified を記録する；`apply_policy` は GPU を自動で書き込まない。`gpu_auto_tick`（2s スロットル）は現在の profile が変化したとき（起動直後の初回を含む）に、その profile が `auto_apply && verified` なら適用する；UMA は読み取り専用。
- 電力能力：`power.probe` は現在の給電状態で高負荷（AC 50W / DC 30W）と低負荷（AC 4W / DC 3W）の「設定→実測」を測定し（3s のウォームアップ後に安定サンプルを取得）、上限/下限を state に書き込む（`pcap_ac`/`pcap_dc` = `min,max,probed`）；`calibrate.start` のステップはその給電状態の実測上限にクランプされる（DC 未測定は既定 20W、AC 未測定はクランプなし）。`calibrate.status` は `cap_mw` を持つ。プローブとキャリブレーションは排他で、キャリブレーション/プローブ実行中の `mode.set`/`style.set`/`policy.apply` は拒否される
- `$LINGHUD_DRYRUN=1`：ハードウェアに触れない（テスト用）


## Fn キーデーモン（2026-12-27 追加）

linghud は起動時に `ll_events_open()` で AT キーボードの evdev を開き、MSC_SCAN `0x81..0x88`（Fn+F1..F8）を監視してアクションを実行する：

| スキャンコード | キー | アクション |
|---|---|---|
| 0x81 | Fn+F1 | `action:window_toggle` を記録し、玲狐 Qt アプリが新しい `at_ms` をポーリングしたらウィンドウを表示/非表示する |
| 0x82 | Fn+F2 | Wi-Fi ホットスポットのオン/オフを切り替え（前回 `hotspot.start` が成功したパラメータを再利用；未設定なら失敗を報告）|
| 0x83 | Fn+F3 | `/run/linghu-btkbd.sock` に接続：状態 off→start、listening/connected→stop |
| 0x84 | Fn+F4 | 仮想ディスプレイを切り替え（`ll_vdisplay_get_state` → `ll_vdisplay_set(!active)`）|
| 0x85 | Fn+F5 | 静音段：mode=smart + style=quiet、ポリシーを適用 |
| 0x86 | Fn+F6 | スマート段：mode=smart + style=performance、ポリシーを適用 |
| 0x87 | Fn+F7 | エキスパート段：mode=manual、ポリシーを適用 |
| 0x88 | Fn+F8 | タッチパッドの有効/無効を切り替え |
| 0xF1/0xF2/0xF4/0xF5 | L1..L4 | 今は処理しない（組合せキーはユーザー設定が必要） |

メソッド：
- `events.get` → `{"enabled":bool,"available":bool,"last":{"key":"F6","action":"mode","ok":true,"msg":"智能档","at_ms":<単調ミリ秒>}}`（`state.get` にも同じ構造の `hotkeys` が含まれる）
- `events.set {"enabled":bool}` → デーモンのオン/オフ（オフにするとキーでアクションが起動しなくなる）
- `events.simulate {"scan":134}` → テスト用：そのスキャンコードに対応するアクションを直接実行（0x81..0x88）
- `touchpad.get` → `{"enabled":bool}`
- `btkeyboard.get` → `/run/linghu-btkbd.sock` の status をプロキシ（`{"state":"off|listening|connected",...}`）；サービスが動作していなければエラーを返す
- `btkeyboard.set {"enable":bool}` → start/stop をプロキシ

ホットスポットのパラメータ（ifname/ssid/psk）は `hotspot.start` の成功後に state ファイル（`hs_if/hs_ssid/hs_psk`）へ書き込まれ、Fn+F2 で再利用される。
