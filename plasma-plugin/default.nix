{ stdenvNoCC, lib }:
stdenvNoCC.mkDerivation {
  pname = "linghu-plasmoid";
  version = "0.1.0";
  src = ./.;
  dontBuild = true;
  installPhase = ''
    install -Dm644 ${../assets/logo/linghu-mark-app.svg} $out/share/icons/hicolor/scalable/apps/linghu.svg
    mkdir -p $out/share/plasma/plasmoids/org.kde.linghu.host
    cp -r metadata.json contents $out/share/plasma/plasmoids/org.kde.linghu.host/
  '';
  meta = {
    description = "Linglong Host Plasma widget (reads linghud state via llctl)";
    license = { shortName = "MITNC-1.1"; fullName = "MIT + No Capture License 1.1"; };
    platforms = lib.platforms.linux;
  };
}
