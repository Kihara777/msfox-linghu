# i18n

界面文字以**中文源文本**为基准。`T("…")` 按当前语言在 `share/linghu/i18n/<lang>.json` 里查表，查不到回退中文。

- 支持语言：`zh`（源文本，无文件）、`en`、`ja`、`pcn`（伪中国语，见 NixKits 的 `translate-pseudocn`）。
- 语言选择：`--lang zh|en|ja|pcn` → 环境变量 `LINGHU_LANG` → 系统 `QLocale`（en/ja，其余回退 zh；`pcn` 需显式指定）。
- 键 = 中文源文本（逐字节一致，含换行与尾部空格）；值 = 译文；空值会被忽略。
- 新增文案：在 `main.cpp` 里写 `T("中文")`，然后给 `en.json` / `ja.json` / `pcn.json` 各加一条同名键。
- 校验：每条 JSON 必须覆盖 `main.cpp` 里全部含 CJK 的 `T(...)` 源字符串（当前 475 条），缺键在英文/日文界面下会回退成中文。

实机截图（`--lang en/ja/pcn`，设备 KDE Wayland）：`docs/screenshots/i18n/`。
