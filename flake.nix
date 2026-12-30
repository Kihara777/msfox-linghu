{
  description = "玲狐 Linghu — 口袋玲珑（Linglong Host）的 Qt 控制面板 / Plasma 6 小组件 / DSH 插件 / 守护服务 / 硬件库与打包";

  inputs = {
    nixpkgs.url = "github:nixos/nixpkgs/c555305170f8bdcc9d420912c04cdf3d6d61d08c";
  };

  outputs = { self, nixpkgs, ... }:
  let
    system = "x86_64-linux";
    pkgs = nixpkgs.legacyPackages.${system};
    liblinghu = pkgs.callPackage ./liblinghu { };
    linghud = pkgs.callPackage ./linghud { inherit liblinghu; };
    linghu-qt = pkgs.callPackage ./qt-app { inherit liblinghu; };
  in {
    # NixOS 模块：services.linghu.{enable, qtApp, btKeyboard, autostart, sunshine, assistant, ...}
    nixosModules.linghu = ./nixos/system/linghud.nix;
    nixosModules.linghud = ./nixos/system/linghud.nix;
    nixosModules.default = ./nixos/system/linghud.nix;

    packages.${system} = {
      inherit liblinghu linghud linghu-qt;
      # Plasma 6 小组件（主机性能）
      linghu-plasmoid = pkgs.callPackage ./plasma-plugin { };
      # 蓝牙键盘（BLE HOGP 外设 daemon）
      bt-keyboard = pkgs.callPackage ./bt-keyboard { };
      # 主机互联 · 文件传输（USB4 host-to-host 的 MTP 替代）
      hostlink = pkgs.callPackage ./hostlink { };
      # 自包含 AppImage（非 NixOS 用）
      linghu-qt-appimage = pkgs.callPackage ./packaging/appimage { };
      # 可搬运组合包（liblinghu + linghud + llctl + linghu-qt）
      linghu-suite = pkgs.callPackage ./packaging {
        inherit liblinghu linghud;
        linglongQt = linghu-qt;
      };
      linghu-tarball = pkgs.callPackage ./packaging/tarball.nix {
        linghu-suite = pkgs.callPackage ./packaging {
          inherit liblinghu linghud;
        linglongQt = linghu-qt;
        };
      };
      default = linghu-qt;
    };
  };
}
