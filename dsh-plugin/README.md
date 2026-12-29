
## 安装（注意链接/拷贝的坑）

- `dsh plugin --profile <name> add <dir>` 用 pnpm 会生成 `node_modules/<pkg>` 符号链接到本仓库；Node 解析
  `@deepseek-ai/dsh-tools` 会从**真实路径**（本仓库）往上找 → 找不到 → 插件 import 失败
  （`ERR_MODULE_NOT_FOUND: Cannot find package '@deepseek-ai/dsh-tools'`）。
- 可行做法：把本目录 **拷贝**进 `~/.dsh/profiles/<name>/node_modules/dsh-linghu`（真实目录），
  profile 的 `cordis.patch.yml` 里加 `- id: dsh-linghu / name: dsh-linghu / config: {}`；
  解析会爬到 `~/.dsh/node_modules/@deepseek-ai`（dsh 安装的 symlink）成功。
- pnpm 的 `add` 还会把 profile 里不在 package.json 的旧包挪到 `node_modules/.ignored/`（本机上就把 `dsh-sentinel` 挪走了，得手动搬回）。
- 装好后用 `/run/dsh/current/lib/.../bin.js` 那样同参数的 node 起一个临时 DSH_HOME 实例可以看 `failed to import`
  来判断加载是否成功。

## 远程测试连接

- linghud 侧：`LINGHUD_TCP=0.0.0.0:7777`（NixOS：`services.linghu.testTcp = "0.0.0.0:7777"`，并开防火墙端口）。默认关闭。
- DSH 插件侧：环境变量 `LINGHUD_ADDR=host:port` 或文件 `~/.config/linghud/addr` 写 `<device-ip>:7777`；
  否则走本地 unix socket（`$LINGHUD_SOCKET` 或 `/run/linghud.sock`）。
