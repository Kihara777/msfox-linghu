{ stdenv, lib, cmake, qt6, liblinghu, ... }:
stdenv.mkDerivation {
  pname = "linghu-qt";
  version = "0.2.0";
  src = ./.;
  nativeBuildInputs = [ cmake qt6.wrapQtAppsHook ];
  # Qt 前端的非 Qt 依赖只有 liblinghu（liblinghu 自己带外部命令依赖闭包）
  buildInputs = [ qt6.qtbase qt6.qtsvg liblinghu ];
  postInstall = ''
    install -Dm644 ${../assets/logo/linghu-mark-app.svg} $out/share/icons/hicolor/scalable/apps/linghu.svg
    install -Dm644 ${../assets/logo/linghu-mark-256.png} $out/share/linghu/linghu-mark.png
    install -Dm644 ${../assets/logo/linghu-mark-app.svg} $out/share/linghu/linghu-mark-app.svg
    install -Dm644 ${../assets/logo/linghu-mark.svg} $out/share/linghu/linghu-mark.svg
    install -Dm644 ${../assets/device/linglong-outline.svg} $out/share/linghu/linglong-outline.svg
    mkdir -p $out/share/linghu/icons
    cp ${../assets/icons}/*.svg $out/share/linghu/icons/
    install -Dm644 ${../assistant/official-models.json} $out/share/linghu/official-models.json
    install -Dm644 ${../assistant/models-catalog.json} $out/share/linghu/models-catalog.json
    mkdir -p $out/share/linghu/i18n
    cp -r ${./i18n}/*.json $out/share/linghu/i18n/
    mkdir -p $out/share/applications
    cat > $out/share/applications/linghu.desktop <<'DESK'
[Desktop Entry]
Type=Application
Name=玲狐
Name[zh_CN]=玲狐
Comment=玲狐 — Linglong Host control panel (linghud client)
Exec=linghu-qt
Icon=linghu
Terminal=false
Categories=System;
DESK
    # 同捆 Plasma 6 小组件（性能 / 玲狐小姐 / 综合）
    mkdir -p $out/share/plasma/plasmoids/org.kde.linghu.host $out/share/plasma/plasmoids/org.kde.linghu.assistant $out/share/plasma/plasmoids/org.kde.linghu.suite
    cp -r ${../plasma-plugin}/host/metadata.json ${../plasma-plugin}/host/contents $out/share/plasma/plasmoids/org.kde.linghu.host/
    cp -r ${../plasma-plugin}/assistant/metadata.json ${../plasma-plugin}/assistant/contents $out/share/plasma/plasmoids/org.kde.linghu.assistant/
    cp -r ${../plasma-plugin}/suite/metadata.json ${../plasma-plugin}/suite/contents $out/share/plasma/plasmoids/org.kde.linghu.suite/
  '';
  meta = {
    description = "玲狐 (Linghu) — Linglong Host control panel (Qt frontend for linghud)";
    license = { shortName = "MITNC-1.1"; fullName = "MIT + No Capture License 1.1"; };
    platforms = lib.platforms.linux;
  };
}
