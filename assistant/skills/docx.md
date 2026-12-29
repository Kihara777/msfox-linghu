# docx — Word 文档（.docx）读取与生成

> 内容按本机工具环境自行编写；参考了 NovaPaw 1.13 内置的 `docx` 技能的能力范围（其原文为 Proprietary，未逐字复制）。

## 什么时候用

用户要创建、读取、修改、提取 .docx 文件（Word 文档）时。

## 本机环境

设备上没有预装 `python3`、`libreoffice`、`pandoc`。用 `shell_exec` 通过 nix 临时提供（首次要下载，需要网络，会被审批）：

- 读文字（纯标准库，无需额外库）：

```bash
nix shell nixpkgs#python3 --command python3 - <<'PY'
import zipfile, re
z = zipfile.ZipFile("a.docx")
x = z.read("word/document.xml").decode("utf-8")
paras = re.split(r"</w:p>", x)
for p in paras[:200]:
    t = "".join(re.findall(r"<w:t[^>]*>([^<]*)</w:t>", p))
    if t.strip():
        print(t)
PY
```

- 生成/编辑：`nix shell nixpkgs#python3Packages.python-docx --command python3`，用 `docx.Document()` 新建，`p = d.add_paragraph("…")`，`d.save("out.docx")`。
- .doc → .docx、转 PDF：`nix shell nixpkgs#libreoffice --command soffice --headless --convert-to pdf a.docx`
- 与 Markdown 互转：`nix shell nixpkgs#pandoc --command pandoc a.md -o a.docx`

## 步骤

1. 先用 `file_read` / `file_list` 确认文件存在与路径。
2. 读：优先上面的 zip + 正则（快）；需要保留标题/表格结构时再上 python-docx 逐段遍历。
3. 写：用户指定路径；未指定就写到 `~/`。写完用 `file_list` 或重新读一遍确认。
4. 提取的内容用摘要回答，不要把大段原文贴满界面。

## 注意

- 只保证文字正确；样式、图片、批注、修订不保证保真。
- `nix shell` 第一次运行慢，命令超时给足（300 秒以上）。
