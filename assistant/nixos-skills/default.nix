{ stdenvNoCC }:
stdenvNoCC.mkDerivation {
  pname = "linghu-nixos-skills";
  version = "0.1.0";
  src = ./.;
  dontBuild = true;
  installPhase = ''
    mkdir -p $out/share/linghu/nixos-skills
    cp -r README.md nixos-modern-cli nixos-garbage-cleanup recover-nixos-config nixos-linux-adaptation.md $out/share/linghu/nixos-skills/
  '';
}
