# ECH-worker GUI 客户端 linux版本

⚠️⚠️⚠️⚠️

仅供测试学习使用, 


ECH-worker目前的缺陷是 重度依赖` cloudflare-ech.com` ，如果cloudflare-ech.com 被墙，ECH-worker 便作废了，
参考 [Cloudflare官方文档](https://developers.cloudflare.com/ssl/edge-certificates/ech/#how-ech-works)

> _The outer ClientHello contains a common name (SNI) that represents that a user is trying to visit an encrypted website on Cloudflare. We chose **cloudflare-ech.com** as the SNI that all websites will share on Cloudflare. Because Cloudflare controls that domain, we have the appropriate certificates to be able to negotiate a TLS handshake for that server name._

目前仅在Archlinux ~小南梁Linux~ 上测试，其他发行版未测试。

整套代码由ai编写，所以崩溃概率较高

部分文件需要从telegram下载，如果没有telegram账号，请从release中下载

### 文件说明：
proxy_set_linux_sh.sh 从v2rayn里扒的，用于设置系统代理

ech-worker是二进制文件 从这里下载 👉 https://t.me/CF_NAT/38899 ，没有账号去release下载

源码是 ech-workers.go 尽量自己编译，可以在releses中下载，来自于 https://t.me/CF_NAT/38904 

ech_worker_gui.py GUI客户端,记得 授予可执行权限 `chmod +x ech_worker_gui.py`，基础运行方式 `./ech_worker_gui.py`，只支持简易分流

ech-worker.desktop 快捷启动文件，放到 ~/.local/share/applications/ 目录下，用的是图标包中 soundcloud的图标

worker.js，来自于 https://t.me/CF_NAT/38899 ，可以在release中下载，作者给的代码里 token 默认为空，尽量自己修改为自己的token,部署到cloudflare worker,可以不绑定自定义域名，
CF_FALLBACK_IPS 按需修改，填proxyip（纯ipv4或ipv6,不追加端口），ipv6地址需要用中括号包起来，需要开放的端口与 “服务器地址”填写的ip相同，通常情况开放443

<img width="1070" height="1051" alt="image" src="https://github.com/user-attachments/assets/403c5a69-3f35-4454-921d-66f7c8072a6f" />

.ech_worker_config.json 为默认配置文件，记得修改 token 为自己的token，"l"字段为监听地址，默认是 127.0.0.1:30000


### 用法：

1. 克隆

```
git clone https://github.com/Pideo1/ECH-gui
```
2. 复制
```
mkdir -p ~/.local/bin
```
```
cp ECH-gui -r ~/.local/bin && chmod +x ~/.local/bin/ECH-gui/*
```
```
cp ECH-gui/ech-worker.desktop ~/.local/share/applications/
```
3. 下载ech-workers-20251201.zip,然后解压，依据系统、系统结构选择二进制文件，复制到ech_worker_gui.py所在目录，
然后改名为ech-workers

4. 按下 Super键，输入 ECH,点击那个 soundcloud图标
<img width="986" height="249" alt="image" src="https://github.com/user-attachments/assets/b11453b0-bcca-4bfc-92d5-4bb9a909b293" />


窗口长下面这样式儿

<img width="870" height="962" alt="image" src="https://github.com/user-attachments/assets/d4fe56f7-33f2-407a-ad2a-925c99c30f7e" />


按照自身需求填写相关内容，

目录结构
<img width="990" height="698" alt="image" src="https://github.com/user-attachments/assets/10cb1cb6-c3cc-42c5-bdb9-e93d23caf9e1" />


### 反代 IP（ProxyIP）

输入区的 **反代 IP（ProxyIP，可选）** 对应命令行 `-pyip`：Worker 直连目标失败时，
改用该地址回退连接（`客户端 → Worker → 反代 IP → 目标`）。

- 支持 IPv4、IPv6（需用 `[]` 包裹，如 `[2001:db8::1]`）、域名；
- 多个地址用英文逗号分隔，Worker 侧按列表依次尝试；
- 留空则由服务端 `_worker.js` 中内置的 `PROXY_IP` 决定；
- 每个配置文件独立保存；「测试」按钮也会带上该设置。

### 节点测速（测试按钮）

顶部配置栏「删除配置」右侧的 **测试** 按钮会依次测试**所有已保存的配置**，
每个配置分别访问两个站点（各代表一种情况）：

| 目标站点 | 代表场景 |
| --- | --- |
| `https://myip.ms/` | 目标站点**未使用** Cloudflare CDN |
| `https://whatismyipaddress.com/` | 目标站点**使用** Cloudflare CDN |

结果形如 `合计 1234 ms（建连 456 / 访问 778）`：

* **建连**：与该配置建立 `WSS(TLS 1.3 + ECH)` 的耗时（不含 ECH 公钥查询）；
* **访问**：发出 `CONNECT` 到收到目标站响应头（TTFB）的耗时；
* 颜色：合计 <1s 绿、1~3s 橙、>3s 或失败 红；附加 `HTTP xxx` 表示连上了但状态码非 200。

行为约定：**串行**执行、可取消；不会启动代理、不占用监听端口，因此**代理运行期间也能测**；
测完**只展示结果**，不会自动切换配置，结果也不落盘。

> ⚠️ 测速由本程序直接发起（不经过系统代理回环），真实使用时本地会有少量额外开销，
> 但配置之间的排序不受影响；若当前有其它 VPN/代理类应用在运行，结果不可比。
>
> 该功能需要与 GUI 同目录的新版 `ech-workers`（支持 `-test`），旧版核心会提示「没有返回测试结果」。
