# linghu-btkbd —— 玲珑蓝牙键盘（BLE HOGP 外设）daemon + CLI + systemd 单元
#
# 接入（主代理做，本目录不改 flake.nix / nixos/system/linghud.nix）：
#   flake.nix:
#     bt-keyboard = pkgs.callPackage ./bt-keyboard { };
#   NixOS 模块（例如在 linghud.nix 里）:
#     systemd.services.linghu-btkbd = {
#       description = "Linglong Bluetooth keyboard (BLE HOGP) daemon";
#       wantedBy = [ "multi-user.target" ];
#       after = [ "bluetooth.service" ];
#       serviceConfig = {
#         ExecStart = "${bt-keyboard}/bin/linghu-btkbd";
#         Restart = "on-failure";
#         RestartSec = 2;
#       };
#     };
{ lib, stdenv, python3, makeWrapper }:
let
  python = python3.withPackages (ps: [ ps.dbus-next ]);
in
stdenv.mkDerivation {
  pname = "linghu-btkbd";
  version = "0.2.0";
  src = ./.;

  nativeBuildInputs = [ makeWrapper ];

  installPhase = ''
    runHook preInstall
    mkdir -p $out/lib/btkbd $out/bin $out/lib/systemd/system
    cp -r btkbd $out/lib/btkbd/btkbd
    makeWrapper ${python}/bin/python3 $out/bin/linghu-btkbd \
      --add-flags "-m btkbd" \
      --set PYTHONPATH "$out/lib/btkbd"
    makeWrapper ${python}/bin/python3 $out/bin/linghu-btkbdctl \
      --add-flags "-m btkbd.cli" \
      --set PYTHONPATH "$out/lib/btkbd"
    cat > $out/lib/systemd/system/linghu-btkbd.service <<EOF
    [Unit]
    Description=Linglong Bluetooth keyboard (BLE HOGP) daemon
    After=bluetooth.service
    Requires=bluetooth.service

    [Service]
    Type=simple
    ExecStart=$out/bin/linghu-btkbd --socket /run/linghu-btkbd.sock --listen-timeout 60
    Restart=on-failure
    RestartSec=2

    [Install]
    WantedBy=multi-user.target
    EOF
    runHook postInstall
  '';

  doCheck = true;
  checkPhase = ''
    runHook preCheck
    PYTHONPATH=. ${python}/bin/python3 -m unittest discover -s tests -p 'test_*.py' -v
    runHook postCheck
  '';

  meta = {
    description = "Linglong Bluetooth keyboard/mouse peripheral (BLE HOGP) daemon and CLI";
    license = { shortName = "MITNC-1.1"; fullName = "MIT + No Capture License 1.1"; };
    platforms = lib.platforms.linux;
  };
}
