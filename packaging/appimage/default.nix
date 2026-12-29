# linghu-qt AppImage — 真·自包含（不依赖 /nix/store，也不依赖宿主 glibc）
#
# 接入 flake.nix（packages.${system} 里加一行）：
#   linghu-qt-appimage = pkgs.callPackage ./packaging/appimage { };
#
# 产物：$out/linghu-qt-0.2.0-x86_64.AppImage
#
# 做法：
#   1. 取 linghu-qt 的未包装二进制（.linghu-qt-wrapped，跳过 wrapQtAppsHook 写死的 /nix/store 路径）
#   2. 用 closureInfo 的完整运行时闭包（linghu-qt/liblinghu/qtbase/qtwayland 的 store-paths）索引所有 .so，按递归 NEEDED 把真正用到的库拷进
#      AppDir/lib；全部 ELF 的 RUNPATH 改成 $ORIGIN（清掉 /nix/store），主程序 interpreter 设标准路径
#   3. 打包 Qt 平台插件（offscreen/minimal/xcb/wayland）、图像格式、TLS、Wayland 子插件
#   4. 捆绑 glibc（loader + libc + nss + gconv）、静态 musl AppRun、文泉驿正黑字体、
#      liblinghu.so（附赠，linghu-qt 本身不链接它）
#   5. mksquashfs（gzip）后直接拼在 AppImage type2 runtime 后面（不用 appimagetool）
{ lib
, stdenvNoCC
, callPackage
, closureInfo
, fetchurl
, patchelf
, binutils
, squashfsTools
, pkgsStatic
, qt6
, glibc
, wqy_zenhei
, ryzenadj
}:

let
  version = "0.2.0"; # 与 qt-app/default.nix 的 version 同步

  qtApp = callPackage ../../qt-app { inherit liblinghu; };
  liblinghu = callPackage ../../liblinghu { };
  # 内置 lunghud 守护：AppImage 自己带后台服务，安装脚本会把它装进 /opt/linghu
  linghud = callPackage ../../linghud { inherit liblinghu; };

  # AppImage type2 runtime。continuous 资产会随上游重建而变化，这里把 2026-10-19 那次的
  # sha256 钉死：上游变了就构建失败（hash mismatch），不会悄悄换掉 runtime。
  runtime = fetchurl {
    url = "https://github.com/AppImage/type2-runtime/releases/download/continuous/runtime-x86_64";
    hash = "sha256-YXqncxTVfIuOT66cPws1r3sw1VKctp6Y9k+SUQ7ZikY=";
  };

  # 静态 musl AppRun：不依赖 /bin/sh（NixOS 没有），也不依赖宿主 glibc。
  appRun = pkgsStatic.stdenv.mkDerivation {
    pname = "linghu-qt-apprun";
    inherit version;
    dontUnpack = true;
    src = ./apprun.c;
    buildPhase = ''
      runHook preBuild
      $CC -static -Os -s $src -o AppRun
      runHook postBuild
    '';
    installPhase = ''
      runHook preInstall
      install -Dm755 AppRun $out/bin/AppRun
      runHook postInstall
    '';
  };

  # 完整运行时闭包（lib.closePropagation 只追 propagatedBuildInputs，会漏掉
  # QtNetwork 的 krb5/libssh2 这类普通 buildInputs —— 所以用 closureInfo 的 store-paths）。
  closure = closureInfo {
    rootPaths = [ qtApp liblinghu linghud ryzenadj qt6.qtbase qt6.qtwayland ];
  };

  qtPlugins = "${qt6.qtbase}/lib/qt-6/plugins";
in
stdenvNoCC.mkDerivation {
  pname = "linghu-qt-appimage";
  inherit version;

  nativeBuildInputs = [ patchelf binutils squashfsTools ];

  buildCommand = ''
    set -euo pipefail
    APPDIR=$TMPDIR/AppDir
    mkdir -p "$APPDIR"/{usr/bin,usr/libexec,bin,usr/lib/qt6/plugins,usr/share/fonts,usr/share/icons/hicolor/scalable/apps,usr/share/applications,usr/share/linglong,lib/gconv}

    # --- 主程序与启动器 ---
    cp -L ${qtApp}/bin/.linghu-qt-wrapped "$APPDIR/usr/bin/linghu-qt"
    cp ${appRun}/bin/AppRun "$APPDIR/AppRun"
    cp -L ${liblinghu}/lib/liblinghu.so "$APPDIR/lib/liblinghu.so"
    # 内置 linghud 守护二进制 + 安装脚本
    cp -L ${linghud}/libexec/linghud "$APPDIR/usr/libexec/linghud"
    cp ${./install-service.sh} "$APPDIR/usr/libexec/install-service.sh"
    chmod 755 "$APPDIR/usr/libexec/linghud" "$APPDIR/usr/libexec/install-service.sh"
    # ryzenadj（TDP 读写；发行版仓库一般没有）→ bin/ryzenadj 是 wrapper：用 AppImage 自带的 glibc loader 运行 libexec 里的真二进制
    cp -L ${ryzenadj}/bin/ryzenadj "$APPDIR/usr/libexec/ryzenadj"
    chmod 755 "$APPDIR/usr/libexec/ryzenadj"
    cat > "$APPDIR/bin/ryzenadj" <<'RYZ'
#!/bin/sh
DIR=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
exec "$DIR/lib/ld-linux-x86-64.so.2" --library-path "$DIR/lib" "$DIR/usr/libexec/ryzenadj" "$@"
RYZ
    chmod 755 "$APPDIR/bin/ryzenadj"
    cp ${../../LICENSE} "$APPDIR/usr/share/linglong/LICENSE"
    mkdir -p "$APPDIR/usr/share/linghu"
    for f in linghu-mark-app.svg linghu-mark.svg linglong-outline.svg official-models.json models-catalog.json; do
      cp ${qtApp}/share/linghu/$f "$APPDIR/usr/share/linghu/$f"
    done
    cp -r ${qtApp}/share/linghu/icons "$APPDIR/usr/share/linghu/icons"
    cp -r ${qtApp}/share/linghu/i18n "$APPDIR/usr/share/linghu/i18n"

    # --- Qt 插件（清单是显式的：Qt 升级改了文件名就在构建期失败） ---
    pushd ${qtPlugins} >/dev/null
    for f in \
      platforms/libqoffscreen.so platforms/libqminimal.so platforms/libqxcb.so platforms/libqwayland.so \
      imageformats/libqgif.so imageformats/libqico.so imageformats/libqjpeg.so \
      xcbglintegrations/libqxcb-egl-integration.so xcbglintegrations/libqxcb-glx-integration.so \
      tls/libqopensslbackend.so tls/libqcertonlybackend.so \
      networkinformation/libqglib.so \
      platforminputcontexts/libcomposeplatforminputcontextplugin.so \
      wayland-decoration-client/*.so wayland-graphics-integration-client/*.so wayland-shell-integration/*.so
    do
      test -e "$f" || { echo "missing Qt plugin: $f" >&2; exit 1; }
      d="$APPDIR/usr/lib/qt6/plugins/$(dirname "$f")"
      mkdir -p "$d"
      cp -L "$f" "$d/$(basename "$f")"
      chmod u+w "$d/$(basename "$f")"
    done
    popd >/dev/null

    # --- 运行时库索引 + 递归 NEEDED 拷贝 ---
    declare -A LIB_INDEX=()
    while IFS= read -r p; do
      [ -d "$p/lib" ] || [ -d "$p/lib64" ] || continue
      while IFS= read -r f; do
        b=$(basename "$f")
        if [ -z "''${LIB_INDEX[$b]:-}" ]; then LIB_INDEX[$b]="$f"; fi
      done < <(find -L "$p" \( -path '*/lib/*' -o -path '*/lib64/*' \) -name '*.so*' 2>/dev/null)
    done < ${closure}/store-paths

    declare -A COPIED=()
    copy_deps() {
      local f=$1 n found
      while IFS= read -r n; do
        [ -z "$n" ] && continue
        [ "$n" = "ld-linux-x86-64.so.2" ] && continue
        if [ -n "''${COPIED[$n]:-}" ] || [ -e "$APPDIR/lib/$n" ]; then continue; fi
        found="''${LIB_INDEX[$n]:-}"
        if [ -z "$found" ]; then
          echo "MISSING runtime library: $n (needed by $f)" >&2
          exit 1
        fi
        COPIED[$n]=1
        cp -L "$found" "$APPDIR/lib/$n"
        chmod u+w "$APPDIR/lib/$n"
        copy_deps "$APPDIR/lib/$n"
      done < <(patchelf --print-needed "$f")
    }

    copy_deps "$APPDIR/usr/bin/linghu-qt"
    copy_deps "$APPDIR/usr/libexec/linghud"
    copy_deps "$APPDIR/usr/libexec/ryzenadj"
    while IFS= read -r f; do copy_deps "$f"; done < <(find "$APPDIR/usr/lib/qt6/plugins" -type f -name '*.so')

    # --- glibc loader / nss / gconv（不拷 gconv-modules.cache：里面是 /nix/store 路径） ---
    cp -L ${glibc}/lib/ld-linux-x86-64.so.2 "$APPDIR/lib/ld-linux-x86-64.so.2"
    for n in libnss_files.so.2 libnss_dns.so.2 libnss_compat.so.2; do
      if [ -e "${glibc}/lib/$n" ]; then cp -L "${glibc}/lib/$n" "$APPDIR/lib/$n"; fi
    done
    cp -rL ${glibc}/lib/gconv/. "$APPDIR/lib/gconv/"
    rm -f "$APPDIR/lib/gconv/gconv-modules.cache"

    # --- 字体（文泉驿正黑：CJK + 拉丁；AppRun 会生成只指向这里的 fonts.conf） ---
    cp -rL ${wqy_zenhei}/share/fonts/. "$APPDIR/usr/share/fonts/"

    # --- 图标与 desktop（顶层 desktop/icon 是 AppImage 规范的入口） ---
    cp ${../../assets/logo/linghu-mark-app-256.png} "$APPDIR/linghu.png"
    cp ${../../assets/logo/linghu-mark-app.svg} "$APPDIR/usr/share/icons/hicolor/scalable/apps/linghu.svg"
    cat > "$APPDIR/linghu.desktop" <<'DESK'
[Desktop Entry]
Type=Application
Name=玲狐
Name[zh_CN]=玲狐
Comment=玲狐 — Linglong Host control panel (linghud client)
Exec=AppRun
Icon=linghu
Terminal=false
Categories=System;
DESK
    cp "$APPDIR/linghu.desktop" "$APPDIR/usr/share/applications/linghu.desktop"

    chmod -R u+w "$APPDIR"

    # --- 清掉 /nix/store 动态引用：RUNPATH=$ORIGIN；带 .interp 的 ELF（主程序与
    # libc.so.6 这种可执行共享库）interpreter 统一设标准路径 ---
    # （实际启动由 AppRun 显式调用 AppDir 里的 loader，不依赖宿主 /lib64）
    while IFS= read -r f; do
      if [ "$(head -c4 "$f" | od -An -tx1 | tr -d ' \n')" = "7f454c46" ]; then
        b=$(basename "$f")
        # loader 是共享对象（无 .interp）；AppRun 是静态 musl ELF（无 .dynamic）——都不用改
        if [ "$b" = "ld-linux-x86-64.so.2" ] || [ "$b" = "AppRun" ]; then continue; fi
        patchelf --set-rpath '$ORIGIN' "$f"
        if patchelf --print-interpreter "$f" >/dev/null 2>&1; then
          patchelf --set-interpreter /lib64/ld-linux-x86-64.so.2 "$f"
        fi
      fi
    done < <(find "$APPDIR" -type f)

    # --- 去掉不必要符号（保留动态符号；不碰 glibc 的库） ---
    while IFS= read -r f; do
      b=$(basename "$f")
      case "$b" in
        libc.so.6|libm.so.6|ld-linux-x86-64.so.2|libpthread.so.0|libdl.so.2|libresolv.so.2|librt.so.1|libnss_*.so.*) continue;;
      esac
      if [ "$(head -c4 "$f" | od -An -tx1 | tr -d ' \n')" = "7f454c46" ]; then
        strip --strip-unneeded "$f" 2>/dev/null || true
      fi
    done < <(find "$APPDIR" -type f)

    cat > "$APPDIR/usr/bin/qt.conf" <<'QTC'
[Paths]
Plugins = ../lib/qt6/plugins
QTC

    # --- squashfs + type2 runtime 拼接 ---
    mksquashfs "$APPDIR" "$TMPDIR/fs.squashfs" \
      -all-root -noappend -comp gzip -Xcompression-level 9 -no-progress -quiet -no-xattrs
    mkdir -p "$out"
    cat ${runtime} "$TMPDIR/fs.squashfs" > "$out/linghu-qt-${version}-x86_64.AppImage"
    chmod 755 "$out/linghu-qt-${version}-x86_64.AppImage"
  '';

  meta = {
    description = "Self-contained AppImage of 玲狐 (linghu-qt) — runs without /nix/store";
    license = { shortName = "MITNC-1.1"; fullName = "MIT + No Capture License 1.1"; };
    platforms = [ "x86_64-linux" ];
  };
}
