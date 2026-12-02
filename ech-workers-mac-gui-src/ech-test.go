package main

// 节点测速（桌面 GUI「测试」按钮的后端）
//
// 设计要点：
//  1. 只使用本次调用的局部配置，不读写代理运行时的全局状态，
//     并且不复用 runProxyServer —— 测试模式跑完就退出，不影响正在运行的代理进程。
//  2. 不监听任何端口，只作为 WebSocket(ECH) 客户端连接 Worker，
//     与真实使用时「每条客户端连接各拨一次 WSS」的结构一致。
//  3. 输出为行协议（制表符分隔），便于 C / Python 两种 GUI 解析：
//       ECH<TAB><ech_ms>
//       SITE<TAB><url><TAB><ok><TAB><total_ms><TAB><ws_ms><TAB><ms><TAB><status><TAB><err>
//       GL<TAB><url><TAB><gl>  （仅当启用 -test-gl 时输出）
//     ok 为 1/0；失败时时间类字段为 -1；err 为中文短句（可能为空）。
//  4. ws_ms 不含 ECH 公钥查询耗时（真实使用中 ECH 只在启动时查询一次），
//     因此同一节点的不同站点之间 ws_ms 可比；total_ms = ws_ms + ms（-test-gl 模式下为完整加载耗时）。

import (
	"bufio"
	"compress/gzip"
	"context"
	"crypto/tls"
	"crypto/x509"
	"encoding/base64"
	"errors"
	"flag"
	"fmt"
	"io"
	"net"
	"net/http"
	"net/url"
	"os"
	"regexp"
	"strings"
	"sync"
	"time"

	"github.com/gorilla/websocket"
)

var (
	testMode      bool
	testURLsArg   string
	testTimeoutMs int
	testExtractGL bool
)

func init() {
	flag.BoolVar(&testMode, "test", false, "测试模式：依次测试各目标站点的访问速度后退出（不启动代理）")
	flag.StringVar(&testURLsArg, "test-urls", "https://myip.ms/,https://whatismyipaddress.com/", "测试模式的目标站点列表，逗号分隔")
	flag.IntVar(&testTimeoutMs, "test-timeout", 15000, "测试模式单站点超时（毫秒）")
	flag.BoolVar(&testExtractGL, "test-gl", false, "测试模式：完整加载响应体并提取 Google/YouTube 判定的地区代码（GL）")
}

const (
	testECHCacheTTL        = 5 * time.Minute
	testWSHandshakeTimeout = 10 * time.Second
	testPingInterval       = 10 * time.Second
	testMaxBodyBytes       = 8 * 1024 * 1024
	testUserAgent          = "Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/124.0.0.0 Safari/537.36"
)

var (
	reYouTubeGL  = regexp.MustCompile(`"GL":"([A-Z]+)"`)
	reLocationGL = regexp.MustCompile(`(?i)[?&]gl=([A-Z]{2})`)
)

// testNodeConfig 一次测速所需的节点配置
type testNodeConfig struct {
	wsServer  string
	dns       string
	echDomain string
	serverIP  string
	token     string
}

// siteTestResult 单个「节点 → 站点」的测速结果
type siteTestResult struct {
	OK      bool
	MS      int64
	WSMS    int64
	TotalMS int64
	Status  int
	GL      string
	Err     string
}

// ======================== ECH 配置缓存 ========================

type testECHCacheEntry struct {
	data []byte
	at   time.Time
}

var (
	testECHCacheMu sync.Mutex
	testECHCache   = make(map[string]testECHCacheEntry)
)

// echForTest 获取指定节点的 ECH 配置，按 dns|echDomain 缓存
func echForTest(cfg testNodeConfig) (data []byte, echMS int64, err error) {
	dns := cfg.dns
	if dns == "" {
		dns = "dns.alidns.com/dns-query"
	}
	domain := cfg.echDomain
	if domain == "" {
		domain = "cloudflare-ech.com"
	}
	key := dns + "|" + domain

	testECHCacheMu.Lock()
	if entry, ok := testECHCache[key]; ok && time.Since(entry.at) < testECHCacheTTL {
		cached := entry.data
		testECHCacheMu.Unlock()
		return cached, 0, nil
	}
	testECHCacheMu.Unlock()

	start := time.Now()
	b64, qerr := queryHTTPSRecord(domain, dns)
	echMS = time.Since(start).Milliseconds()
	if qerr != nil {
		return nil, echMS, fmt.Errorf("ECH 查询失败: %v", qerr)
	}
	if b64 == "" {
		return nil, echMS, errors.New("ECH 查询失败: 未找到 ECH 参数")
	}
	raw, derr := base64.StdEncoding.DecodeString(b64)
	if derr != nil {
		return nil, echMS, fmt.Errorf("ECH 查询失败: Base64 解码失败: %v", derr)
	}

	testECHCacheMu.Lock()
	testECHCache[key] = testECHCacheEntry{data: raw, at: time.Now()}
	testECHCacheMu.Unlock()
	return raw, echMS, nil
}

// ======================== 与节点建立 WebSocket ========================

type testDialFunc func(cfg testNodeConfig, echBytes []byte) (*websocket.Conn, error)

// dialWSTest 是 dialWebSocketWithECH 的参数化版本：配置全部来自 cfg
func dialWSTest(cfg testNodeConfig, echBytes []byte) (*websocket.Conn, error) {
	host, port, path, err := parseServerAddr(cfg.wsServer)
	if err != nil {
		return nil, err
	}

	tlsCfg, err := buildTLSConfigWithECH(host, echBytes)
	if err != nil {
		return nil, fmt.Errorf("构建 TLS 配置失败: %v", err)
	}

	dialer := websocket.Dialer{
		TLSClientConfig:  tlsCfg,
		HandshakeTimeout: testWSHandshakeTimeout,
		ReadBufferSize:   65536,
		WriteBufferSize:  65536,
	}
	if cfg.token != "" {
		dialer.Subprotocols = []string{cfg.token}
	}
	if cfg.serverIP != "" {
		ip := cfg.serverIP
		dialer.NetDial = func(network, address string) (net.Conn, error) {
			_, p, serr := net.SplitHostPort(address)
			if serr != nil {
				return nil, serr
			}
			ipHost := ip
			if userHost, userPort, splitErr := net.SplitHostPort(ip); splitErr == nil {
				ipHost = userHost
				p = userPort
			} else {
				ipHost = strings.TrimSuffix(strings.TrimPrefix(ip, "["), "]")
			}
			return net.DialTimeout(network, net.JoinHostPort(ipHost, p), testWSHandshakeTimeout)
		}
	}

	wsURL := fmt.Sprintf("wss://%s:%s%s", host, port, path)
	conn, _, err := dialer.Dial(wsURL, nil)
	if err != nil {
		return nil, err
	}
	return conn, nil
}

// testConnectMessage 构造与 handleTunnel 完全一致的隧道请求报文
func testConnectMessage(target string) string {
	if proxyIP != "" {
		return fmt.Sprintf("CONNECT:%s||%s", target, proxyIP)
	}
	return fmt.Sprintf("CONNECT:%s|", target)
}

// ======================== WebSocket → net.Conn ========================

// wsTunnelConn 把隧道 WebSocket 包装成 net.Conn，供 tls.Client / HTTP 读写使用。
// 数据帧语义与 handleTunnel 一致：二进制帧为数据，文本帧 "CLOSE" 表示对端关闭。
type wsTunnelConn struct {
	ws      *websocket.Conn
	writeMu sync.Mutex
	pending []byte
	closed  bool
}

func newWSTunnelConn(ws *websocket.Conn) *wsTunnelConn {
	return &wsTunnelConn{ws: ws}
}

func (c *wsTunnelConn) Read(p []byte) (int, error) {
	for {
		if len(c.pending) > 0 {
			n := copy(p, c.pending)
			c.pending = c.pending[n:]
			return n, nil
		}

		mt, data, err := c.ws.ReadMessage()
		if err != nil {
			return 0, err
		}
		if mt == websocket.TextMessage {
			if string(data) == "CLOSE" {
				return 0, io.EOF
			}
			continue
		}
		if len(data) == 0 {
			continue
		}

		n := copy(p, data)
		if n < len(data) {
			c.pending = append(c.pending[:0], data[n:]...)
		}
		return n, nil
	}
}

func (c *wsTunnelConn) Write(p []byte) (int, error) {
	c.writeMu.Lock()
	defer c.writeMu.Unlock()
	if err := c.ws.WriteMessage(websocket.BinaryMessage, p); err != nil {
		return 0, err
	}
	return len(p), nil
}

func (c *wsTunnelConn) Close() error {
	if c.closed {
		return nil
	}
	c.closed = true
	c.writeMu.Lock()
	_ = c.ws.WriteMessage(websocket.TextMessage, []byte("CLOSE"))
	c.writeMu.Unlock()
	return c.ws.Close()
}

func (c *wsTunnelConn) LocalAddr() net.Addr  { return c.ws.LocalAddr() }
func (c *wsTunnelConn) RemoteAddr() net.Addr { return c.ws.RemoteAddr() }

func (c *wsTunnelConn) SetDeadline(t time.Time) error {
	if err := c.ws.SetReadDeadline(t); err != nil {
		return err
	}
	return c.ws.SetWriteDeadline(t)
}

func (c *wsTunnelConn) SetReadDeadline(t time.Time) error  { return c.ws.SetReadDeadline(t) }
func (c *wsTunnelConn) SetWriteDeadline(t time.Time) error { return c.ws.SetWriteDeadline(t) }

// ======================== 测量 ========================

// testOneSite 测量一次「节点 → 站点」：WSS 建连 → CONNECT 握手 → TLS → GET → 响应头（-test-gl 时继续读取完整响应体并提取地区代码）
func testOneSite(cfg testNodeConfig, targetURL string, timeoutMs int, extractGL bool, echBytes []byte, dialFn testDialFunc) siteTestResult {
	res := siteTestResult{MS: -1, WSMS: -1, TotalMS: -1}

	if timeoutMs <= 0 {
		timeoutMs = 15000
	}
	deadline := time.Now().Add(time.Duration(timeoutMs) * time.Millisecond)

	u, err := url.Parse(targetURL)
	if err != nil || u.Host == "" {
		res.Err = "无效的目标地址"
		return res
	}
	host := u.Hostname()
	port := u.Port()
	if port == "" {
		if u.Scheme == "https" {
			port = "443"
		} else {
			port = "80"
		}
	}
	target := net.JoinHostPort(host, port)

	// 1) 建立到节点的 WSS
	t0 := time.Now()
	wsConn, err := dialFn(cfg, echBytes)
	if err != nil {
		res.Err = testErrText("节点连接失败", err)
		return res
	}
	res.WSMS = time.Since(t0).Milliseconds()
	defer wsConn.Close()

	// 2) 隧道握手
	_ = wsConn.SetWriteDeadline(deadline)
	if err := wsConn.WriteMessage(websocket.TextMessage, []byte(testConnectMessage(target))); err != nil {
		res.Err = testErrText("隧道建立失败", err)
		return res
	}
	_ = wsConn.SetReadDeadline(deadline)
	_, msg, err := wsConn.ReadMessage()
	if err != nil {
		if isTimeoutErr(err) {
			res.Err = "隧道建立超时"
		} else {
			res.Err = testErrText("隧道建立失败", err)
		}
		return res
	}
	response := string(msg)
	if strings.HasPrefix(response, "ERROR:") {
		res.Err = "隧道建立失败: " + response
		return res
	}
	if response != "CONNECTED" {
		res.Err = fmt.Sprintf("隧道建立失败: 意外响应 %s", response)
		return res
	}

	// 3) 保活（与真实路径一致）
	stopPing := make(chan struct{})
	defer close(stopPing)
	go func() {
		ticker := time.NewTicker(testPingInterval)
		defer ticker.Stop()
		for {
			select {
			case <-ticker.C:
				_ = wsConn.WriteControl(websocket.PingMessage, nil, time.Now().Add(5*time.Second))
			case <-stopPing:
				return
			}
		}
	}()

	// 4) TLS + HTTP GET，默认计时到收到响应头（TTFB）；extractGL 时继续读取完整响应体并提取 GL
	t1 := time.Now()
	finish := func(e error) siteTestResult {
		res.MS = time.Since(t1).Milliseconds()
		if e != nil {
			res.Err = e.Error()
		} else {
			res.OK = true
			if extractGL {
				res.TotalMS = time.Since(t0).Milliseconds()
			} else {
				res.TotalMS = res.WSMS + res.MS
			}
		}
		return res
	}

	tunnel := newWSTunnelConn(wsConn)
	_ = tunnel.SetDeadline(deadline)

	var rw net.Conn = tunnel
	if u.Scheme == "https" {
		roots, rerr := x509.SystemCertPool()
		if rerr != nil {
			return finish(fmt.Errorf("加载系统根证书失败: %v", rerr))
		}
		tlsConn := tls.Client(tunnel, &tls.Config{
			MinVersion: tls.VersionTLS12,
			ServerName: host,
			RootCAs:    roots,
		})
		if herr := tlsConn.HandshakeContext(context.Background()); herr != nil {
			return finish(errors.New(testErrText("TLS 握手失败", herr)))
		}
		rw = tlsConn
	}

	req, rerr := http.NewRequest("GET", targetURL, nil)
	if rerr != nil {
		return finish(fmt.Errorf("无效的目标地址: %v", rerr))
	}
	path := u.RequestURI()
	if path == "" {
		path = "/"
	}
	acceptEncoding := "identity"
	if extractGL {
		acceptEncoding = "gzip"
	}
	request := fmt.Sprintf("GET %s HTTP/1.1\r\nHost: %s\r\nUser-Agent: %s\r\nAccept: */*\r\nAccept-Encoding: %s\r\nConnection: close\r\n\r\n",
		path, u.Host, testUserAgent, acceptEncoding)
	if _, werr := io.WriteString(rw, request); werr != nil {
		if isTimeoutErr(werr) {
			return finish(errors.New("请求超时"))
		}
		return finish(errors.New(testErrText("请求失败", werr)))
	}

	resp, rerr := http.ReadResponse(bufio.NewReader(rw), req)
	if rerr != nil {
		if isTimeoutErr(rerr) {
			return finish(errors.New("请求超时"))
		}
		return finish(errors.New(testErrText("请求失败", rerr)))
	}
	defer resp.Body.Close()

	res.Status = resp.StatusCode
	if extractGL {
		var bodyReader io.Reader = resp.Body
		if strings.EqualFold(resp.Header.Get("Content-Encoding"), "gzip") {
			gz, gerr := gzip.NewReader(resp.Body)
			if gerr != nil {
				return finish(errors.New(testErrText("解压响应失败", gerr)))
			}
			defer gz.Close()
			bodyReader = gz
		}
		body, readErr := io.ReadAll(io.LimitReader(bodyReader, testMaxBodyBytes))
		if readErr != nil {
			if isTimeoutErr(readErr) {
				return finish(errors.New("读取响应超时"))
			}
			return finish(errors.New(testErrText("读取响应失败", readErr)))
		}
		if m := reYouTubeGL.FindSubmatch(body); len(m) >= 2 {
			res.GL = string(m[1])
		} else if m := reLocationGL.FindStringSubmatch(resp.Header.Get("Location")); len(m) >= 2 {
			res.GL = strings.ToUpper(m[1])
		}
	}
	return finish(nil)
}

// ======================== 测试模式入口 ========================

// runTestMode 执行测试模式：按 -test-urls 依次测试，输出行协议后返回退出码
func runTestMode() int {
	urls := splitTestURLs(testURLsArg)
	if len(urls) == 0 {
		fmt.Fprintln(os.Stderr, "测试模式：未指定目标站点")
		return 2
	}
	if serverAddr == "" {
		fmt.Fprintln(os.Stderr, "测试模式：缺少服务端地址 -f")
		fmt.Printf("ECH\t-1\n")
		for _, u := range urls {
			printSiteLine(u, siteTestResult{MS: -1, WSMS: -1, TotalMS: -1, Err: "缺少服务端地址"})
			if testExtractGL {
				fmt.Printf("GL\t%s\t\n", sanitizeField(u))
			}
		}
		return 2
	}

	cfg := testNodeConfig{
		wsServer:  strings.TrimSpace(serverAddr),
		dns:       strings.TrimSpace(dnsServer),
		echDomain: strings.TrimSpace(echDomain),
		serverIP:  strings.TrimSpace(serverIP),
		token:     strings.TrimSpace(token),
	}

	echBytes, echMS, err := echForTest(cfg)
	fmt.Printf("ECH\t%d\n", echMS)
	if err != nil {
		fmt.Fprintf(os.Stderr, "%v\n", err)
		for _, u := range urls {
			printSiteLine(u, siteTestResult{MS: -1, WSMS: -1, TotalMS: -1, Err: err.Error()})
			if testExtractGL {
				fmt.Printf("GL\t%s\t\n", sanitizeField(u))
			}
		}
		return 1
	}

	code := 0
	for _, u := range urls {
		res := testOneSite(cfg, u, testTimeoutMs, testExtractGL, echBytes, dialWSTest)
		if !res.OK && code == 0 {
			code = 1
		}
		printSiteLine(u, res)
		if testExtractGL {
			fmt.Printf("GL\t%s\t%s\n", sanitizeField(u), sanitizeField(res.GL))
		}
	}
	return code
}

func printSiteLine(u string, res siteTestResult) {
	fmt.Println(formatSiteLine(u, res))
}

// formatSiteLine 生成一行结果协议（制表符分隔，共 8 个字段）
func formatSiteLine(u string, res siteTestResult) string {
	ok := 0
	if res.OK {
		ok = 1
	}
	return fmt.Sprintf("SITE\t%s\t%d\t%d\t%d\t%d\t%d\t%s",
		sanitizeField(u), ok, res.TotalMS, res.WSMS, res.MS, res.Status, sanitizeField(res.Err))
}

func sanitizeField(s string) string {
	s = strings.ReplaceAll(s, "\r", " ")
	s = strings.ReplaceAll(s, "\n", " ")
	s = strings.ReplaceAll(s, "\t", " ")
	return strings.TrimSpace(s)
}

func splitTestURLs(csv string) []string {
	var out []string
	for _, part := range strings.Split(csv, ",") {
		part = strings.TrimSpace(part)
		if part != "" {
			out = append(out, part)
		}
	}
	return out
}

// ======================== 错误文本 ========================

func isTimeoutErr(err error) bool {
	if err == nil {
		return false
	}
	var ne net.Error
	if errors.As(err, &ne) && ne.Timeout() {
		return true
	}
	return strings.Contains(strings.ToLower(err.Error()), "timeout")
}

// testErrText 把底层错误转成给用户看的中文短句
func testErrText(prefix string, err error) string {
	if err == nil {
		return prefix
	}
	if isTimeoutErr(err) {
		return prefix + ": 超时"
	}
	if errors.Is(err, io.EOF) || errors.Is(err, io.ErrUnexpectedEOF) {
		return prefix + ": 连接被对方关闭"
	}
	return prefix + ": " + err.Error()
}
