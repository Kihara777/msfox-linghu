{ stdenvNoCC, lib }:
stdenvNoCC.mkDerivation {
  pname = "linghu-plasmoid";
  version = "0.2.0";
  src = ./.;
  dontBuild = true;
  installPhase = ''
    install -Dm644 ${../assets/logo/linghu-mark-app.svg} $out/share/icons/hicolor/scalable/apps/linghu.svg
    mkdir -p $out/share/plasma/plasmoids/org.kde.linghu.host $out/share/plasma/plasmoids/org.kde.linghu.assistant $out/share/plasma/plasmoids/org.kde.linghu.suite
    cp -r host/metadata.json host/contents $out/share/plasma/plasmoids/org.kde.linghu.host/
    cp -r assistant/metadata.json assistant/contents $out/share/plasma/plasmoids/org.kde.linghu.assistant/
    cp -r suite/metadata.json suite/contents $out/share/plasma/plasmoids/org.kde.linghu.suite/
  '';
  meta = {
    description = "Linghu Plasma widgets (performance, assistant, suite)";
    license = { shortName = "MITNC-1.1"; fullName = "MIT + No Capture License 1.1"; };
    platforms = lib.platforms.linux;
  };
}
