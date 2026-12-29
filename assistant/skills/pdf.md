# pdf — PDF 读取与生成

> 内容按本机工具环境自行编写；参考了 NovaPaw 1.13 内置的 `pdf` 技能的能力范围（其原文为 Proprietary，未逐字复制）。

## 什么时候用

用户要对 PDF 做任何事：读文字、看页数、抽取页面、转图片、把文本/文档转成 PDF。

## 本机环境

设备上没有预装 `pdftotext`、`python3`、`libreoffice`、`pandoc`。用 `shell_exec` 加 `nix shell`：

- 读文字到屏幕：`nix shell nixpkgs#poppler-utils --command pdftotext -layout a.pdf -`
- 页数与元数据：`nix shell nixpkgs#poppler-utils --command pdfinfo a.pdf`
- 渲染成图片：`nix shell nixpkgs#poppler-utils --command pdftoppm -png -r 120 a.pdf out`
- 合并/拆页：`pdfunite` / `pdftoppm` 同包；`qpdf --pages`（`nixpkgs#qpdf`）
- 文本转 PDF：`nix shell nixpkgs#typst --command typst compile a.typ a.pdf`（或 `pandoc` + typst 后端）
- Office 转 PDF：`nix shell nixpkgs#libreoffice --command soffice --headless --convert-to pdf a.docx`

## 步骤

1. `pdftotext -layout … -` 先读正文（长文档用 `-f`/`-l` 限制页范围，如 `-f 1 -l 5`）。
2. 需要定位某页或版面信息时再用 `pdftoppm` 渲染图片，配合 `file_read` 看图（返回的是路径）。
3. 生成 PDF 后确认文件存在（`file_list`）并报告路径。

## 注意

- 扫描版 PDF 没有文字层，`pdftotext` 会空；如实说明，不要编造内容。
- 页数多时分段读，避免一次输出过长。
