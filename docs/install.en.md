# Installation Guide

[中文](install.md) | English | [日本語](install.ja.md) | [偽中国語](install.pcn.md)

## NixOS (Declarative)

1. Add this repository as a flake input (or `path:/path/to/msfox-linghu`)
2. Import the module into your system configuration and enable optional components:

```nix
nixpkgs.lib.nixosSystem {
  system = "x86_64-linux";
  specialArgs = { hostUser = "alice"; };  # local login name (module arg, not a NixOS option)
  modules = [
    inputs.linghu.nixosModules.linghu
    ({ config, ... }: {
      services.linghu = {
        enable = true;     # linghud service + linglong group + add <user> to the group
        # qtApp bundles the Plasma 6 widget (no separate plasmoid option)
        qtApp = true;      # linghu-qt control panel (with tray icon + .desktop)
        autostart = false; # start linghu-qt in the tray after login
        btKeyboard = false; # Bluetooth keyboard (BLE HOGP peripheral) service linghu-btkbd (Fn+F3 control; needs bluetoothd)
        webSearch = true;  # bundle a local SearXNG (127.0.0.1:8888, JSON) for Ms. Linghu's web_search/web_fetch; set false to disable declaratively
        webSearchPort = 8888; # local SearXNG port (127.0.0.1 only)
        assistantArgs = []; # optional: declarative default llama-server args (used only when no runtime args exist; the Local Models page apply writes runtime args that take precedence, no rebuild needed)
      };
      # Ms. Linghu (local assistant) includes DeepSeek-R1-Distill-Qwen-1.5B Q4_K_M by default (model downloaded at build time + modelPresets);
      # To add more models: services.linghu.assistantModels.<id> = { fileName; url; hash; parameters?; }; see docs/linghu-assistant.md.
      # Device dependencies: ryzen_smu module + ryzenadj (already included in Linglong's hosts/linglong.nix)
      boot.extraModulePackages = [ config.boot.kernelPackages.ryzen-smu ];
      boot.kernelModules = [ "ryzen_smu" ];
    })
  ];
}
```

3. `nixos-rebuild switch`, then `systemctl status linghud`; verify with `llctl state.get`.

Component source paths: `liblinghu/` (C library), `linghud/` (service), `plasma-plugin/`, `qt-app/`, `dsh-plugin/`;
all can be built individually through the root flake's `packages.x86_64-linux.*`: `liblinghu`, `linghud`, `linghu-qt`,
`linghu-plasmoid`, `linghu-suite`, `linghu-tarball`.

## Other Systems (Non-NixOS)

**AppImage (recommended, frontend)**: `nix build github:Kihara777/msfox-linghu#linghu-qt-appimage`
→ `linghu-qt-0.2.0-x86_64.AppImage` (self-contained: Qt platform plugins, fonts, glibc and liblinghu.so are all bundled; no dependency on /nix/store).
On NixOS or in FUSE-restricted environments, use `APPIMAGE_EXTRACT_AND_RUN=1 ./linghu-qt-0.2.0-x86_64.AppImage`.
**Note that this is the linghu-qt frontend**: it needs a running `linghud` service (root) to have data; NixOS users use `services.linghu.enable`,
other systems build and run it themselves according to `linghud/README.md`.

**Portable directory**: `nix build <project root>#linghu-suite` produces a directory (`bin/llctl`, `bin/linghu-qt`, `libexec/linghud`,
`lib/liblinghu.so`, `include/linghu.h`, `share/linglong/docs…`). It still depends on /nix/store (Qt, glibc, etc.) and
only runs on NixOS or in an environment with a Nix store.

Example systemd unit:

```ini
[Unit]
Description=Linglong Host shared daemon
After=systemd-udevd.service

[Service]
ExecStart=/opt/linglong/libexec/linghud
Environment=LINGHUD_GROUP=linglong
Restart=on-failure

[Install]
WantedBy=multi-user.target
```

For the dependency list, see `llctl deps.get` / `liblinghu`'s `ll_dependencies()` (missing dependencies fail explicitly, never silently).

**Web search (optional, needs SearXNG)**: `web_search` / `web_fetch` require a local or reachable SearXNG instance (JSON API). On NixOS it is bundled via `services.linghu.webSearch`; on other systems provide your own, for example with the upstream Docker image:

```sh
docker run -d --name searxng -p 127.0.0.1:8888:8080 \
  -v searxng:/etc/searxng searxng/searxng
```

Make SearXNG's `settings.yml` include `json` in `search.formats` (e.g. `formats: [html, json]`), and check that `curl 'http://127.0.0.1:8888/search?q=test&format=json'` returns JSON. Then point linghu-qt at it: set the environment variable `LINGHU_WEB_SEARCH_URL=http://127.0.0.1:8888`, or write `/etc/linghu/web-search.json`: `{"enabled":true,"url":"http://127.0.0.1:8888"}`. Without SearXNG the web tools are not offered (other features are unaffected).
