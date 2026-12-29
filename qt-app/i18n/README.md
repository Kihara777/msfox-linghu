# i18n

界面文字是**中文源文本**；`T("…")` 按当前语言（`--lang zh|en|ja|pcn`、`LINGHU_LANG`、或系统 QLocale）在 `share/linghu/i18n/<lang>.json` 里查表，查不到回退中文。

- 键 = 中文源文本（JSON 字符串），值 = 译文；空值会被忽略。
- 安装位置：`share/linghu/i18n/{en,ja,pcn}.json`（zh 不用文件，源即中文）。
- 源字符串清单（当前提取）：`/tmp/i18n-keys.json`（469 条）。
- 新增译文：只改对应 json，不动代码。
