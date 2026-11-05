namespace EchWorkersManager.Models
{
    public class ProxyConfig
    {
        public string Domain { get; set; } = "ech.sjwayrhz9.workers.dev:443";
        public string IP { get; set; } = "saas.sin.fan";
        public string Token { get; set; } = "miy8TMEisePcHp$K";
        /// <summary>反代 IP（ProxyIP，可选）：Worker 直连目标失败时的回退地址，支持 IPv4/IPv6/域名，多个用逗号分隔</summary>
        public string ProxyIp { get; set; } = "";
        public string LocalAddress { get; set; } = "127.0.0.1:30000";
        public int HttpProxyPort { get; set; } = 10809;
        public string RoutingMode { get; set; } = "绕过大陆";

        public string SocksHost
        {
            get
            {
                var parts = LocalAddress.Split(':');
                return parts.Length > 0 ? parts[0] : "127.0.0.1";
            }
        }

        public int SocksPort
        {
            get
            {
                var parts = LocalAddress.Split(':');
                return parts.Length > 1 ? int.Parse(parts[1]) : 30000;
            }
        }
    }
}