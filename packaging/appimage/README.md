# linghu-qt AppImage（真·自包含）

把「玲狐 / linghu-qt」（Qt6 Widgets 应用）打成**不依赖 `/nix/store`、也不依赖宿主 glibc**
的 AppImage type2。2026-12-27 实测产物 60,295,672 字节（约 57.5 MiB）。

- 构建入口：`packaging/appimage/default.nix`（`packaging/appimage/apprun.c` 是静态启动器）
- 校验脚本：`packaging/appimage/verify.sh`
- 产物：`$out/linghu-qt-0.2.0-x86_64.AppImage`

## 构建

### 方式一：接入 flake（主代理在 `flake.nix` 的 `packages.${system}` 里加一行）

```nix
# flake.nix → packages.${system} 内，与 linghu-qt 并列
linghu-qt-appimage = pkgs.callPackage ./packaging/appimage { };
```

然后：

```console
$ nix build .#linghu-qt-appimage
$ ls result/
linghu-qt-0.2.0-x86_64.AppImage
```

不需要额外参数：`default.nix` 自己在 pkgs 里绑定 `qt6`、`glibc`、`wqy_zenhei`、`pkgsStatic`、
`closureInfo` 等；`qt-app` 与 `liblinghu` 通过 `callPackage ../../{qt-app,liblinghu} {}`
构建，和 flake 里的 `linghu-qt` / `liblinghu` 是同一个 derivation。

### 方式二：不改 flake，临时构建（本次实际用的命令）

```console
$ cd ~/Kitsunome/projects/msfox-linghu
$ nix --extra-experimental-features 'nix-command flakes' build --impure \
    --expr "let f = builtins.getFlake \"path:$PWD\";
            p = f.inputs.nixpkgs.legacyPackages.x86_64-linux;
            in p.callPackage $PWD/packaging/appimage {}"
```

产物在 `./result/linghu-qt-0.2.0-x86_64.AppImage`。

## AppDir 结构

```
AppDir/
├── AppRun                     静态 musl ELF（不依赖 /bin/sh，约 53 KiB；见 apprun.c）
├── linghu.desktop             顶层 desktop（Name=玲狐, Icon=linghu, Exec=AppRun）
├── linghu.png                 256×256（从 assets/logo/linghu-mark-app-256.png）
├── lib/
│   ├── ld-linux-x86-64.so.2   glibc 2.44 的 loader（AppRun 显式调用它）
│   ├── libc.so.6 / libm.so.6 / libnss_*.so.* / …
│   ├── libQt6{Core,Gui,Widgets,Network,DBus,WaylandClient,…}.so.6
│   ├── 其余按 NEEDED 递归收进来的依赖（lib/ 共 108 个条目：107 个 .so + gconv/ 目录）
│   ├── gconv/                 glibc iconv 模块（GCONV_PATH 指向它）
│   └── liblinghu.so         附赠：linghu-qt 不链接它
├── usr/bin/
│   ├── linghu-qt              取 qt-app 的 .linghu-qt-wrapped（未包装的真实二进制）
│   └── qt.conf                Plugins = ../lib/qt6/plugins
├── usr/lib/qt6/plugins/       platforms（offscreen/minimal/xcb/wayland）、
│                              imageformats、tls、networkinformation、
│                              xcbglintegrations、platforminputcontexts、
│                              wayland-{decoration,graphics-integration,shell-integration}-*
├── usr/share/fonts/           wqy-zenhei.ttc（文泉驿正黑，17 MB）
├── usr/share/icons/hicolor/scalable/apps/linghu.svg
├── usr/share/applications/linghu.desktop
└── usr/share/linglong/LICENSE
```

总大小解包后约 140 MB；squashfs（gzip -9）约 60 MB。

## 它怎么做到自包含

1. **运行库**：以 `qt-app` 输出的真实二进制为根，在 `closureInfo`（`linghu-qt` / `liblinghu` /
   `qtbase` / `qtwayland` 的完整运行时闭包）里索引所有 `lib*/**/*.so*`，按 `patchelf --print-needed`
   **递归**把用到的库拷进 `AppDir/lib/<soname>`。找不到就在构建期失败（不静默）。
2. **清掉 /nix/store 动态引用**：每个 ELF 的 `RUNPATH` 改成 `$ORIGIN`；带 `.interp` 的
   （主程序，以及 `libc.so.6` 这种可执行共享库）interpreter 统一设 `/lib64/ld-linux-x86-64.so.2`。
   运行时不走内核 interpreter：`AppRun` 直接
   `$APPDIR/lib/ld-linux-x86-64.so.2 --inhibit-cache --library-path $APPDIR/lib $APPDIR/usr/bin/linghu-qt`，
   所以 NixOS 没有 `/lib64/ld-linux-x86-64.so.2` 也照样跑。
3. **环境**：`AppRun` 设置 `QT_PLUGIN_PATH`、`QT_QPA_PLATFORM_PLUGIN_PATH`、`XDG_DATA_DIRS`；
   每次运行在 `/tmp/linghu-qt-<uid>/fonts.conf` 生成只指向 `AppDir/usr/share/fonts` 的 fontconfig
   配置（AppDir 的挂载路径带随机后缀，静态 `FONTCONFIG_FILE` 无法预知）；`GCONV_PATH` 指向
   `AppDir/lib/gconv`；`APPDIR` 从 `/proc/self/exe` 推出，不信任继承来的环境变量。
4. **打包**：`mksquashfs -all-root -comp gzip -Xcompression-level 9` 后与 AppImage type2 runtime
   直接 `cat` 拼接（不用 appimagetool）。runtime 固定为
   `AppImage/type2-runtime` continuous 资产 2026-10-19 的 sha256
   （`sha256-YXqncxTVfIuOT66cPws1r3sw1VKctp6Y9k+SUQ7ZikY=`）；上游重建就会 hash mismatch 而构建失败。
5. **strip**：除 glibc 的库与 loader 外做 `strip --strip-unneeded`（保留动态符号）。

## 验证（2026-12-27 实测）

### verify.sh（宿主，NixOS）

```console
$ nix shell nixpkgs#patchelf nixpkgs#binutils --command \
    bash packaging/appimage/verify.sh /tmp/appimage-build/linghu-qt-0.2.0-x86_64.AppImage
PASS: AppImage runtime offset = 944632 (AppImage runtime version: https://github.com/AppImage/type2-runtime/commit/fedfad5)
PASS: AppDir 结构齐全（AppRun/desktop/icon/loader/Qt 平台插件/字体）
PASS: desktop 为 linghu.desktop（Name=玲狐, Icon=linghu）
PASS: 384 个 ELF 的 NEEDED/RPATH/RUNPATH/INTERP 里没有 /nix/store
INFO: 25 个文件仍含编译期字面串 /nix/store（不代表动态加载会读它；隔离运行判据在下）
PASS: 隔离运行（/nix/store 遮空 + env -i + offscreen）存活 8s：解包的 AppRun
PASS: 隔离运行（/nix/store 遮空 + env -i + offscreen）存活 8s：AppImage --appimage-extract-and-run
RESULT: PASS
```

`verify.sh` 的隔离判据是：在 `unshare -r -m` 的 user+mount namespace 里用
`mount -t tmpfs -o size=1m tmpfs /nix/store` 把 `/nix/store` 遮空（确认 `masked=0`），
`env -i` 清环境，`QT_QPA_PLATFORM=offscreen`，跑 8 秒超时后进程仍存活（exit 124）才算过；
缺工具 / unshare 不可用退出码 2（**未验证，不是通过**）。

### 设备（玲珑，<device-ip>，Wayland 会话）

把最终 AppImage 拷到设备 `/tmp` 后：

```console
# 非隔离 Wayland
$ timeout 6 env -i HOME=~ XDG_RUNTIME_DIR=/run/user/1000 \
    WAYLAND_DISPLAY=wayland-1 QT_QPA_PLATFORM=wayland \
    /tmp/linghu-final.AppImage --appimage-extract-and-run
exit=124   # 事件循环存活到 timeout，stderr/stdout 都是 0 字节

# 隔离（遮掉 /nix/store）Wayland
$ timeout 8 env -i HOME=~ XDG_RUNTIME_DIR=/run/user/1000 WAYLAND_DISPLAY=wayland-1 \
    PATH=/run/current-system/sw/bin:/run/wrappers/bin unshare -r -m bash -c \
    'mount -t tmpfs -o size=1m tmpfs /nix/store || exit 90;
     export HOME=~ XDG_RUNTIME_DIR=/run/user/1000 WAYLAND_DISPLAY=wayland-1 QT_QPA_PLATFORM=wayland;
     exec /tmp/linghu-final.AppImage --appimage-extract-and-run'
masked=0
exit=124   # stderr 0 字节
```

也就是说：**在真实 Wayland 会话里，`/nix/store` 被清空后窗口进程仍能启动并跑过 8 秒**。
另做了两个对照（证明不是「刚好能跑」）：

- `QT_QPA_PLATFORM=xcb`（无 X server）→ `qt.qpa.xcb: could not connect to display :99`、
  `Available platform plugins are: minimal, wayland-*, wayland, xcb, offscreen`
  → 说明 xcb 插件本身加载成功，只是没有显示端；
- `QT_QPA_PLATFORM=wayland`（不存在的 socket）→ `Failed to create wl_display (No such file or directory)`
  → 说明 wayland 插件加载成功（否则会是 `Could not load the Qt platform plugin`）。

### 直接执行（FUSE）在 NixOS 上不行 —— 这是宿主限制，不是 AppImage 的问题

```console
$ env -i HOME=/tmp QT_QPA_PLATFORM=offscreen ./linghu-qt-0.2.0-x86_64.AppImage
Error: $FUSERMOUNT_PROG not set
open dir error: No such file or directory
exit=127
```

NixOS 没有 AppImage runtime 期望的 `fusermount` 环境。三种跑法都可用：
`./…AppImage --appimage-extract-and-run`、
`APPIMAGE_EXTRACT_AND_RUN=1 ./…AppImage`、
或 `nix run nixpkgs#appimage-run -- ./…AppImage`（后者本次未实测）。

## 已知限制 / 未验证

- **架构**：只支持 `x86_64-linux`（runtime 与 loader 路径写死 x86_64）。
- **glibc**：自带 2.44 的 loader 与库，不依赖宿主 glibc；但要求宿主内核满足 glibc 2.44
  的最低版本（未在旧内核上实测）。
- **FUSE**：NixOS 上没有可用的 `FUSERMOUNT_PROG`（见上）；不是所有发行版都能直接双击执行。
- **xcb / X11**：只证明插件能装载（无 X server 对照），**未在真实 X11 会话里验证窗口**。
  Wayland 在设备真机验证；offscreen 在宿主与设备验证。
- **字体**：只捆了文泉驿正黑；没有捆 Qt 翻译（`.qm`）和 glibc 的 locale archive
  （应用界面中文是硬编码的；Qt 标准对话框为英文）。
- **编译期字面串**：25 个文件里仍有 `/nix/store` 字符串（glibc 的 gconv/locale 路径、
  glib 的 locale 路径、xcb-cursor 的图标路径、部分 C++ 头文件路径等）。它们**不是**
  NEEDED/RPATH/INTERP 动态引用；隔离运行已验证不依赖。非 NixOS 上这些次要特性会退化
  （翻译、图标查找等），不影响启动。
- **AppImage 特性**：没有做签名、没有 update information（不支持 AppImageUpdate/zsync）。
  desktop 集成依赖 AppImageLauncher 等外部工具（本次未测）。
- **功能验证**：只验到「启动后事件循环存活」；未做 UI 交互/linghud 面板功能验证。
- **`liblinghu.so`**：随包附赠（拷进 `AppDir/lib/`），但 `linghu-qt` 本身不链接它
  （它经 `/run/linghud.sock` 与 linghud 通信）；要用 `linghud` 的工具需另带。
- 产物文件权限是 Nix store 的只读模式（`nix build` 的 `result/` 链接到 store 时）。
  拷出到普通路径后需要可执行位（store 文件本身带 `+x`）。

## 复跑校验

```console
$ nix shell nixpkgs#patchelf nixpkgs#binutils --command \
    bash packaging/appimage/verify.sh result/linghu-qt-0.2.0-x86_64.AppImage
```
