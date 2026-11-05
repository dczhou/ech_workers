# ECH Workers Windows 客户端（C / Win32）

纯 Win32 图形界面，与 Go 编写的 `ech-workers.exe` 配套使用。

## 文件

| 文件 | 说明 |
| --- | --- |
| `main.c` | 全部界面与逻辑（C99 + Win32 API） |
| `resource.rc` / `logo.ico` | 图标资源 |
| `build.bat` | 本地编译脚本（需要 MinGW gcc） |

两个可执行文件必须放在同一目录：

```
ECHWorkersGUI.exe   图形界面
ech-workers.exe     Go 核心（由 GUI 自动调用）
```

## 编译

```bat
cd ech-workers-windows-gui-src
windres resource.rc -o resource.o
gcc -Wall -Wextra -std=c99 -finput-charset=UTF-8 -fexec-charset=GBK -Os -s ^
    -o ECHWorkersGUI.exe resource.o main.c ^
    -luser32 -lkernel32 -lcomctl32 -lgdi32 -mwindows
```

或直接运行 `build.bat`。发布包由 [`.github/workflows/build-desktop.yml`](../.github/workflows/build-desktop.yml) 在线构建。

## 反代 IP（ProxyIP）

「高级选项 (可选)」中的 **反代IP(域名)** 对应命令行 `-pyip`：Worker 直连目标失败时，
改用该地址回退连接（`客户端 → Worker → 反代 IP → 目标`）。

- 支持 IPv4、IPv6（需用 `[]` 包裹）、域名；多个用英文逗号分隔；
- 留空则由服务端 `_worker.js` 内置的 `PROXY_IP` 决定；
- 每个服务器配置独立保存（写入 `config.ini` 的 `pyip=` 项）；「测试」按钮同样会带上它。

## 节点测速（测试按钮）

「服务器管理」区域「删除」右侧的 **测试** 按钮会依次测试**所有已保存的服务器**，
每个服务器分别访问两个站点（各代表一种情况）：

| 目标站点 | 代表场景 |
| --- | --- |
| `https://myip.ms/` | 目标站点**未使用** Cloudflare CDN |
| `https://whatismyipaddress.com/` | 目标站点**使用** Cloudflare CDN |

结果显示为 `合计 1234 ms（建连 456 / 访问 778）`：

- **建连**：与该服务器建立 `WSS(TLS 1.3 + ECH)` 的耗时（不含 ECH 公钥查询）；
- **访问**：发出 `CONNECT` 到收到目标站响应头（TTFB）的耗时；
- 失败时显示中文原因（节点连接失败 / 隧道建立失败 / 请求超时 等）。

实现方式：以 `-test` 参数启动同目录的 `ech-workers.exe` 子进程并解析其输出，
因此与真实使用完全同一条链路；测试**不会**占用代理监听端口，**代理运行期间也能测**。
测完只展示结果，不自动切换服务器、不写回配置。

> 该功能需要新版 `ech-workers.exe`（支持 `-test`）；旧版会提示「没有返回测试结果」。
