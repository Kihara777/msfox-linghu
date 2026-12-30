<p align="center">
  <img src="assets/logo/linghu-mark-app-256.png" width="128" alt="玲狐 Linghu">
</p>

<h1 align="center">玲狐 Linghu</h1>

<p align="center"><a href="README.md">中文</a> | English | <a href="README.ja.md">日本語</a> | <a href="README.pcn.md">偽中国語</a></p>

<p align="center">
  <strong>The Linux control panel for Pocket Linglong</strong>
</p>

<p align="center">
  <a href="https://github.com/Kihara777/msfox-linghu/releases/tag/v0.2.0"><img src="https://img.shields.io/badge/release-v0.2.0-7C40F2?style=flat-square" alt="Release v0.2.0"></a>
  <a href="LICENSE"><img src="https://img.shields.io/badge/license-MITNC--1.1-6354B8?style=flat-square" alt="License MITNC-1.1, source-available"></a>
  <br>
  <img src="https://img.shields.io/badge/platform-NixOS%20%2F%20Linux-3979AC?style=flat-square" alt="Target platform NixOS / Linux">
  <img src="https://img.shields.io/badge/desktop-Qt%206%20%C2%B7%20KDE%20Plasma%206-087EAA?style=flat-square" alt="Desktop components Qt 6 and KDE Plasma 6">
</p>

Linghu provides a Qt control panel and KDE Plasma 6 widgets for **Pocket Linglong (Linglong Host, an AMD Ryzen 7 8840U folding-keyboard host)**. You can check power draw, temperature and fan speed, switch between System, Smart and Expert modes, and configure the iGPU separately for each performance profile.

This is a community project, not an official Linglong product.

- **First install on NixOS** → [Install the service and desktop components with the flake module](#nixos-installation)
- **`linghud` already running on this machine** → [Download the Qt frontend AppImage (v0.2.0, x86_64)](https://github.com/Kihara777/msfox-linghu/releases/download/v0.2.0/linghu-qt-0.2.0-x86_64.AppImage)

> [!IMPORTANT]
> The [v0.2.0 release page](https://github.com/Kihara777/msfox-linghu/releases/tag/v0.2.0) only provides the Qt frontend, not the background service.
> **Without a running `linghud`, the panel has no hardware data.** On other Linux distributions, first [set up the background service](docs/install.en.md).

![Linghu home page: service connected; the system status card shows CPU and GPU temperatures, power draw, fan speed, performance mode and power state; on the right is a line drawing of the Pocket Linglong device, with seven feature entries below.](docs/screenshots/qt-breezeblack/design-p0-home.png)

<p align="center">
  <sub>Real-device screenshots taken with <strong>NixKits' BreezeBlack theme</strong> (KDE Plasma 6, <code>breeze-black</code> color scheme and style).</sub>
</p>

<p align="center">
  <a href="docs/screenshots/qt-breezeblack/design-p2-gpu.png">iGPU Tuning</a>
  ·
  <a href="docs/screenshots/qt-breezeblack/design-p6-chat.png">Local assistant "Ms. Linghu"</a>
</p>

## NixOS Installation

Add the input at the top level of your existing `flake.nix`:

```nix
inputs.linghu.url = "github:Kihara777/msfox-linghu";
```

Accept `linghu` in the `outputs` arguments, and merge the following settings into the target host's `nixpkgs.lib.nixosSystem`. Replace `alice` with your local login name, keeping existing modules and arguments.

```nix
specialArgs.hostUser = "alice";
modules = [
  # Keep existing host modules
  linghu.nixosModules.linghu
  {
    services.linghu.enable = true;
    services.linghu.sunshine = false;
    services.linghu.assistant = false;
    services.linghu.comfyui = false;
    services.linghu.webSearch = false;
  }
];
```

This example installs `linghud` and the Qt panel (`qtApp` is enabled by default, including the Plasma 6 widget), and explicitly disables Sunshine, the local assistant and ComfyUI, which are enabled by default. The Bluetooth keyboard service `btKeyboard` and login autostart `autostart` can be enabled as needed. See [module options](nixos/system/linghud.nix).

After rebuilding and switching the system as usual, check whether the service is running, whether device state can be read, and which dependencies are still missing:

```sh
systemctl status linghud
llctl state.get
llctl deps.get
```

## Components and Documentation

The Qt panel, Plasma widget and DSH plugin share one `linghud`. It runs as root and accesses hardware through `liblinghu`. Frontends communicate with it over the local socket `/run/linghud.sock`.

| Use | Components and source |
| --- | --- |
| Desktop control | [linghu-qt](qt-app/) manages performance, iGPU, Wi-Fi hotspot, keyboard mode and virtual display; [linghu-plasmoid](plasma-plugin/) shows host status and switches modes in the Plasma panel |
| Service and hardware | [linghud](linghud/) provides the background service and the `llctl` CLI client; [liblinghu](liblinghu/) provides the C interface |
| Bluetooth keyboard | [bt-keyboard](bt-keyboard/) lets Pocket Linglong be used as a Bluetooth keyboard peripheral |
| Assistant and integration | [assistant](assistant/) provides the "Ms. Linghu" character, skills and model configuration; [dsh-plugin](dsh-plugin/) lets DeepSeek Harness call `linghud` |
| Local models | The "Local Models" page in [linghu-qt](qt-app/): schema-driven model configuration (Qwen4-35B-A3B and more), HF/ModelScope download sources, asset list with download gating, blacklist; applying restarts `llama-server` with the selected arguments (no router). Catalog: `assistant/models-catalog.json` |
| Packaging and assets | [packaging](packaging/) builds the AppImage, tarball and `linghu-suite`; [assets](assets/) contains icons and device line art |

[Installation Guide](docs/install.en.md) · [Component Architecture](docs/architecture.en.md) · [linghud Protocol](docs/linghud-protocol.en.md) · [liblinghu C ABI](docs/liblinghu-api.en.md) · [Interface Design Guidelines](docs/design/visual-language.md)

## Scope

Verified on real hardware only on the combination of Pocket Linglong hardware, NixOS and KDE Wayland. Other environments and the Orca screen reader experience have not been verified.

This repository provides components and NixOS modules, not a complete host configuration. The full-host NixOS configuration, reverse-engineering and collection records, and acceptance records are kept in a private repository.

## License and Assets

[MIT + No Capture License (MITNC-1.1)](LICENSE) is a source-available license, **not an OSI-approved open-source license**.

Original design assets are released under this repository's license. Third-party assets in screenshots, such as the Linglong OEM wallpaper and the KDE BreezeBlack theme, belong to their respective rights holders; see [Asset Notice](ASSETS.md).
