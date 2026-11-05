```
命令行执行如下：
ech-win -l 127.0.0.1:30000 -f cf绑定域名[pages.dev]:443 -pyip tw.william.us.ci -token xxx -ip 优选域名或者ip(ipv4或ipv6)
ech-win -f cf绑定域名:443 -pyip tw.william.us.ci -token xxx -ip 104.16.0.0
ech-win -f cf绑定域名:443 -pyip 211.48.77.114:12312 -token xxx -ip 104.16.0.0

Usage of ech-win:
  -dns string
        ECH 查询 DoH 服务器 (default "dns.alidns.com/dns-query")
  -ech string
        ECH 查询域名 (default "cloudflare-ech.com")
  -f string
        服务端地址 (格式: x.x.workers.dev:443)
  -ip string
        指定服务端 IP（绕过 DNS 解析）
  -l string
        代理监听地址 (支持 SOCKS5 和 HTTP) (default "127.0.0.1:30000")
  -pyip string
        代理服务器 IP（用于 Worker 连接回退，proxyip）
  -token string
        身份验证令牌
```
##### 注：workers、pages、snippets三种部署都支持, TOKEN=xxx 部署时请更换

## 反代 IP（ProxyIP）

`-pyip` 即反代 IP：客户端在 `CONNECT` 消息中把该地址传给 Worker，
Worker 直连目标失败时改用该 IP 回退连接，链路为
`客户端 → Worker → 反代 IP → 目标`。

- 支持 IPv4、IPv6（需用 `[]` 包裹，如 `[2a00:1098:2b::1:6815:5881]`）和域名；
- 多个地址可用英文逗号分隔（`_worker.js` 中按列表依次尝试）；
- 留空则使用服务端 `_worker.js` 中内置的 `PROXY_IP`；
- 各平台 GUI 的对应设置项：**反代 IP（ProxyIP，可选）**，每个节点（Profile）独立保存。

### 各版本支持情况

| 版本 | 设置项名称 | 位置 | 独立保存 |
| --- | --- | --- | --- |
| 命令行 | `-pyip` | 启动参数 | — |
| Android | 反代 IP（ProxyIP，可选） | 主界面 | 每节点 |
| Windows（C/Win32） | 反代IP(域名) | 高级选项 (可选) | 每服务器 |
| macOS（PyQt5） | 反代IP(域名) | 高级选项 (可选) | 每服务器 |
| Linux（GTK3） | 反代 IP（ProxyIP，可选） | 输入区 | 每配置 |
| OpenWrt LuCI | 反代 IP（ProxyIP，可选） | 高级设置 | 单实例 |
| Windows（C# Manager） | 反代IP(域名) | 主界面 | 单实例 |

示例：

```bash
# IPv4
ech-workers -f your-worker.workers.dev:443 -pyip 1.2.3.4
# IPv6（必须用 [] 包裹）
ech-workers -f your-worker.workers.dev:443 -pyip "[2a00:1098:2b::1:6815:5881]"
# 域名，多个用英文逗号分隔（Worker 侧按顺序尝试）
ech-workers -f your-worker.workers.dev:443 -pyip "proxyip.example.com,1.2.3.4"
```

> 桌面版 GUI 的「测试」按钮会把该设置一并传入测试进程，因此测速结果反映的
> 就是带反代 IP 的真实链路。

## 节点测速（桌面版 GUI）

Windows / macOS / Linux 三个 GUI 的「服务器管理」控件组内、「删除」按钮右侧都有 **测试** 按钮：
一键依次测试**所有已保存的服务器/配置**，每个节点分别访问

| 目标站点 | 代表场景 |
| --- | --- |
| `https://myip.ms/` | 目标站点**未使用** Cloudflare CDN |
| `https://whatismyipaddress.com/` | 目标站点**使用** Cloudflare CDN |

结果显示 `合计 1234 ms（建连 456 / 访问 778）`（建连 = WSS+TLS1.3+ECH 握手，访问 = 到响应头的 TTFB）。
测速串行执行、可取消，不启动代理也不占用监听端口，因此代理运行期间同样可以测；
测完**只展示结果**，不会自动切换节点。

实现上由 GUI 调用 `ech-workers -test` 子进程并解析行协议输出，与真实使用同一条链路：

```
ECH<TAB><ech_ms>
SITE<TAB><url><TAB><ok><TAB><total_ms><TAB><ws_ms><TAB><ms><TAB><status><TAB><err>
```

> 命令行也可直接使用：`ech-workers -f 域名:443 -test -test-urls "https://myip.ms/,https://whatismyipaddress.com/"`
>
> 注意：`-pyip`（反代 IP）目前只有命令行与 Android 客户端支持，桌面 GUI 尚无该设置项。
