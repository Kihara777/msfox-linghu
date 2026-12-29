# packaging

- `default.nix` → `linghu-suite`：把 `liblinghu.so` / `linghu.h` / `linghud` / `llctl` / `linghu-qt` / docs / LICENSE 装到一个目录
- `tarball.nix` → `linghu-suite-tarball`：把 linghu-suite 打成 `linghu-suite-0.1.0-x86_64-linux.tar.xz`（34 KB，压缩后）——**依赖 `/nix/store`，只在 NixOS 上可用**，不是自包含的通用包（要做真·通用包还需 AppImage 捆绑 Qt 依赖）
- AppImage 自包含打包见 `packaging/appimage/README.md`（`flake` 包 `linghu-qt-appimage`，~57.5 MiB，不依赖 /nix/store）；NixKits 薄封装见 `nixkits/README.md`（源私有时只能本地暂存）
