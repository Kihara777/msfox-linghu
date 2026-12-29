# 玲狐（Linghu）

口袋玲珑（Linglong Host，AMD Ryzen 7 8840U 折叠键盘主机）的社区项目：Qt 控制面板、Plasma 6 小组件、DSH 插件、守护服务与硬件控制库，以及面向非 NixOS 的 AppImage。

**非玲珑（Linglong）官方产品**——开源社区项目。

## 组件

| 组件 | 路径 | 说明 |
|---|---|---|
| linghu-qt | `qt-app/` | 控制面板（Qt6 Widgets，8 页：性能 / 核显 / 热点 / 键盘 / 虚拟屏幕 / 玲狐小姐 / 关于设备） |
| linghu-plasmoid | `plasma-plugin/` | Plasma 6 小组件（主机性能：功耗/温度/风扇/模式/玲狐小姐快捷输入） |
| dsh-plugin | `dsh-plugin/` | DeepSeek Harness 插件（`linghu` / `linghu_install` 工具，可让 DSH 直接调 linghud） |
| linghud | `linghud/` | 共享守护服务（root；unix socket `/run/linghud.sock`，JSON-line 协议） |
| liblinghu | `liblinghu/` | C ABI 硬件控制库（EC/风扇/灯/传感器/TDP/触摸板/热点/虚拟显示…） |
| bt-keyboard | `bt-keyboard/` | 蓝牙键盘 HOGP 外设 daemon（`linghu-btkbd`） |
| packaging | `packaging/` | AppImage / tarball / linghu-suite 打包 |
| assistant | `assistant/` | 「玲狐小姐」本地助手（llama.cpp）的人格文件、skills、模型表 |
| assets | `assets/` | logo、图标、设备线稿 |

## NixOS 安装

```nix
{
  inputs.linghu.url = "github:Kihara777/msfox-linghu";
  # ...
  modules = [ linghu.nixosModules.linghu ];
  services.linghu = {
    enable = true;          # linghud 服务 + linghu-qt（同捆 Plasma 小组件）
    # qtApp = true; btKeyboard = true; autostart = true;
    # sunshine = true; assistant = true;
  };
}
```

> `nixosModules.linghu` 只挂服务与组件，**不是**完整的 NixOS 主机配置。

## 非 NixOS（AppImage）

```bash
nix build github:Kihara777/msfox-linghu#linghu-qt-appimage
# 产物 linghu-qt-0.1.0-x86_64.AppImage；NixOS/FUSE 受限时用 APPIMAGE_EXTRACT_AND_RUN=1
```

## 文档

- [`docs/architecture.md`](docs/architecture.md) — 组件与进程架构
- [`docs/linghud-protocol.md`](docs/linghud-protocol.md) — linghud JSON-line 协议
- [`docs/liblinghu-api.md`](docs/liblinghu-api.md) — liblinghu C ABI
- [`docs/install.md`](docs/install.md) — 安装与组件配置
- [`docs/design/visual-language.md`](docs/design/visual-language.md) — 界面视觉语言规范（含 GPT 复核记录、实拍证据）
- [`docs/design/`](docs/design/) — 设计复核（v1–v4）、逐轮实施台账、交付报告、对比度脚本
- [`ASSETS.md`](ASSETS.md) — 资产与所有权声明

## 不在本仓库的内容

口袋玲珑设备的完整 NixOS 主机配置（桌面/系统/home）、逆向分析与采集记录、验收记录留在私有仓库，不随本仓库公开。可贡献给 nixpkgs 的设备硬件配置另行提交。

## 许可证

**MIT + No Capture License (MITNC-1.1)**（`LICENSE`）——Source-Available（**不是** OSI 认证的开源许可），许可以原文为准。

## 资产与所有权

自有设计资产随本仓库许可发布；第三方 / 外来资产（玲珑 OEM 名称与壁纸、KDE BreezeBlack 等）的所有权归原权利人，详见 [`ASSETS.md`](ASSETS.md)。
