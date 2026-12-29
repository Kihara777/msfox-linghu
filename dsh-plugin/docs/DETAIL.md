# Linghu — Linglong host control

Provides the `linglong` tool, which talks to the shared `linghud` service over
the JSON-lines socket: UNIX `/run/linghud.sock` (override `$LINGHUD_SOCKET`) by default, or TCP for remote testing
(env `LINGHUD_ADDR=host:port` or file `~/.config/linghud/addr` containing `host:port`; linghud side enables it with `$LINGHUD_TCP=host:port`).

Also registers `linghu_install` (target `nixos` | `generic`): returns installation instructions
(NixOS flake module snippet / linghu-suite folder + systemd unit).

Methods: `deps.get`, `state.get`, `sensors.get`, `fan.set`, `led.set`,
`touchpad.set`, `tdp.get`, `tdp.set`, `mode.get`/`mode.set`,
`style.set`, `profiles.get`/`profile.set`, `policy.apply`.

Before invoking a hardware method the plugin queries `deps.get` and refuses with
an explicit `missing dependencies` result when a dependency for that feature is
not satisfied. No silent pass-through.

Limits: requires a running linghud (root) and the host hardware; all real
hardware access happens in linghud, not in this plugin.
