# pptx — PowerPoint 演示文稿（.pptx）读取与生成

> 内容按本机工具环境自行编写；参考了 NovaPaw 1.13 内置的 `pptx` 技能的能力范围（其原文为 Proprietary，未逐字复制）。

## 什么时候用

用户要读、做、改 .pptx（PowerPoint）演示文稿时。

## 本机环境

设备上没有预装 `python3`/`libreoffice`。用 `shell_exec` 通过 nix：

- 读：`nix shell nixpkgs#python3Packages.python-pptx --command python3`

```python
from pptx import Presentation
p = Presentation("a.pptx")
for i, s in enumerate(p.slides, 1):
    for sh in s.shapes:
        if sh.has_text_frame and sh.text_frame.text.strip():
            print(f"[slide {i}] {sh.text_frame.text}")
```

- 写：同样 python-pptx：`prs = Presentation(); s = prs.slides.add_slide(prs.slide_layouts[1]); s.shapes.title.text = "标题"; s.placeholders[1].text = "要点"; prs.save("out.pptx")`
- 转 PDF：`nix shell nixpkgs#libreoffice --command soffice --headless --convert-to pdf a.pptx`
- 不解压也能读：pptx 是 zip，`ppt/slides/slide1.xml` 里是文本（正则提取）

## 步骤

1. 先读 slide 数与前几页文本，向用户确认主题。
2. 按用户要点一页一个主题（标题 + 3–5 条要点），不要堆长段落。
3. 保存后确认文件存在并报路径。

## 注意

- 版式、主题、图表、动画不保证保真；只保证文本与基本页面结构。
- 输出大文件用 shell 写，不要把整份内容贴进对话框。
