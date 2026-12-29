# xlsx — 电子表格（.xlsx）读取与生成

> 内容按本机工具环境自行编写；参考了 NovaPaw 1.13 内置的 `xlsx` 技能的能力范围（其原文为 Proprietary，未逐字复制）。

## 什么时候用

用户要读、写、改 .xlsx 表格（汇总、筛选、公式、多表）时。

## 本机环境

设备上没有预装 `python3`。用 `shell_exec` 加 nix：

- 读：`nix shell nixpkgs#python3Packages.openpyxl --command python3`

```python
import openpyxl
wb = openpyxl.load_workbook("a.xlsx", data_only=True)
for ws in wb.worksheets:
    print("==", ws.title, ws.max_row, ws.max_column)
    for row in ws.iter_rows(min_row=1, max_row=min(ws.max_row, 30), values_only=True):
        print(row)
```

- 写：

```python
import openpyxl
wb = openpyxl.Workbook(); ws = wb.active; ws.title = "汇总"
ws.append(["日期", "项目", "金额"])
ws.append(["2026-01-01", "示例", 100])
wb.save("out.xlsx")
```

- 转 CSV：`nix shell nixpkgs#libreoffice --command soffice --headless --convert-to csv a.xlsx`

## 步骤

1. 先看有哪些 sheet、行列数，再决定是否全读；大表只读前 N 行并说明。
2. `data_only=True` 取计算结果（公式单元格会给出缓存值，若无缓存则为 None）。
3. 写表时一行表头、数据紧随；保存后确认文件。

## 注意

- 图表、条件格式、透视表不保证保真。
- 不要把整张表粘进对话框，按用户问题汇总。
