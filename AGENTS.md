# AGENTS

本仓库（玲狐 / msfox-linghu）的协作约定。

## 语言约定（2026-12-31，狐莉定）

> 整个玲狐项目，底层 c++，ai 部分可以用 nodejs，不用任何 Python 和 rust 等语言，纯粹，易于移植和维护

- **底层**（系统服务、协议、投屏、蓝牙键盘、Qt 应用）：C++。（现有 `liblinghu` / `linghud` 的 C 属于这一层。）
- **AI 部分**：Node.js。
- **不再用 Python、Rust 或其他语言写新代码。**
- 现有的 Python 代码逐步迁到 C++，迁移前保持可用：
  - `linghucast`：1510 行
  - `bt-keyboard`：2071 行
  - `hostlink`：500 行
  - `tests`：91 行
  （2026-12-31 的盘点，合计约 4172 行。）
