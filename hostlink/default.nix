{ lib, stdenvNoCC, python3, makeWrapper }:
stdenvNoCC.mkDerivation {
  pname = "linghu-hostlink";
  version = "0.2.0";
  src = ./.;
  nativeBuildInputs = [ makeWrapper ];
  dontBuild = true;
  installPhase = ''
    runHook preInstall
    mkdir -p $out/lib/hostlink $out/bin
    install -m644 hostlinkd.py $out/lib/hostlink/hostlinkd.py
    makeWrapper ${python3}/bin/python3 $out/bin/linghu-hostlinkd \
      --add-flags "$out/lib/hostlink/hostlinkd.py"
    runHook postInstall
  '';
  meta = {
    description = "Linghu host-link file transfer service (USB4 host-to-host HTTP)";
    license = { shortName = "MITNC-1.1"; fullName = "MIT + No Capture License 1.1"; };
    platforms = lib.platforms.linux;
  };
}
