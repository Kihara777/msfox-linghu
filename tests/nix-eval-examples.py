#!/usr/bin/env python3
"""三份安装示例的 Nix 求值测试（README / docs/install.md / dsh-plugin 的 NIXOS_SNIPPET）。

用本地 flake 的 `nixosModules.linghu` 组装一个最小 nixosSystem，求值
`config.services.linghu.enable` —— 示例里写的东西必须真的能被 Nix 求值。
运行：python3 tests/nix-eval-examples.py
"""
from __future__ import annotations

import pathlib
import re
import subprocess
import sys

ROOT = pathlib.Path(__file__).resolve().parent.parent


def nix_blocks(text: str) -> list[str]:
    return re.findall(r"```nix\n(.*?)\n```", text, re.S)


def readme_block() -> str:
    for b in nix_blocks((ROOT / "README.md").read_text(encoding="utf-8")):
        if "specialArgs.hostUser" in b and "modules" in b:
            return b
    raise SystemExit("README.md: 找不到含 specialArgs.hostUser 的 nix 代码块")


def install_block() -> str:
    for b in nix_blocks((ROOT / "docs/install.md").read_text(encoding="utf-8")):
        if "nixosModules.linghu" in b and "nixosSystem" in b:
            return b
    raise SystemExit("docs/install.md: 找不到 nixosSystem 示例块")


def dsh_block() -> str:
    js = (ROOT / "dsh-plugin/index.js").read_text(encoding="utf-8")
    m = re.search(r"const NIXOS_SNIPPET = \[(.*?)\]\.join\('\\n'\);", js, re.S)
    if not m:
        raise SystemExit("dsh-plugin/index.js: 找不到 NIXOS_SNIPPET")
    lines = re.findall(r"^\s*'(.*?)',?\s*$", m.group(1), re.M)
    return "\n".join(lines)


def expr_readme(block: str) -> str:
    return (
        'let\n'
        f'  linghu = builtins.getFlake "path:{ROOT}";\n'
        '  nixpkgs = linghu.inputs.nixpkgs;\n'
        'in (nixpkgs.lib.nixosSystem {\n'
        '  system = "x86_64-linux";\n'
        f'{block}\n'
        '}).config.services.linghu.enable'
    )


def expr_outer(block: str) -> str:
    return (
        'let\n'
        f'  linghu = builtins.getFlake "path:{ROOT}";\n'
        '  nixpkgs = linghu.inputs.nixpkgs;\n'
        '  inputs = { linghu = linghu; };\n'
        f'in ({block}).config.services.linghu.enable'
    )


def main() -> int:
    cases = [
        ("README", expr_readme(readme_block())),
        ("docs/install.md", expr_outer(install_block())),
        ("dsh-plugin NIXOS_SNIPPET", expr_outer(dsh_block())),
    ]
    bad = 0
    for name, expr in cases:
        p = subprocess.run(
            ["nix", "eval", "--impure", "--json", "--expr", expr],
            cwd=str(ROOT), capture_output=True, text=True, timeout=600,
        )
        out = p.stdout.strip()
        if p.returncode != 0 or out != "true":
            bad += 1
            print(f"FAIL {name}: rc={p.returncode} out={out[:40]}")
            print((p.stderr or "").strip()[-800:])
        else:
            print(f"ok   {name}")
    print(f"{len(cases) - bad}/{len(cases)} 示例可求值")
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
