# GAMS 境内诊断收件箱

## 客户端选择

在「帮助 → 反馈… → 诊断反馈…」或异常退出窗口中，用户每次手动选择所在地区。选择中国大陆并点击发送后，客户端执行一次 `POST https://114.55.10.104/gams/feedback/v1`，设置 `X-GAMS-Region: CN`，仅 HTTP 201 视为收到。使用系统代理，用户可单独勾选本次直连。拒绝跳转、证书错误和明文回退。不后台排队。连接失败后可导出 JSON。

选择其他地区只打开 GitHub Issues 新建页，不联系此接收端。草稿 URL 含报告，可能进入浏览器历史，提交后公开。原有 GitHub 和邮件模板不附带诊断。地区由用户声明，不做 IP 定位。接收端检查标记，无法验证实际地理位置。

## 收集范围

- 必填为程序版本及位数、类型和用户填写的简述。异常退出允许空简述，另含前次版本及位数、八位异常码或 `unclean`。没有异常码时无法区分崩溃、停电或强制终止。
- 系统信息默认关闭。用户勾选后加入当前操作系统、CPU 型号和逻辑线程、整 GiB 内存、屏幕分辨率、刷新率、缩放、GPU 型号、Vulkan API 版本、驱动整数及初始化结果。
- 不自动读取或上传地图正文、文件路径、账号、序列号、机器标识、内存转储、截图或日志。描述最多 240 字，拒绝常见路径、地图文件名、连续长数字和邮箱等。自由文本仍需用户自行检查。设备组合可能具有辨识性。
- nginx 为限流短暂处理源地址，每分钟 6 次，允许短时突发。反馈站点关闭访问日志，丢弃错误日志，不向 Python 转发 IP 或 Cookie。其他站点、网络代理、云平台的记录不在本服务控制范围内。
- 仅允许白名单字段。单次最多 4096 字节，最多保留 10000 条，满时返回 503。库中只有接收时间和 JSON。启动及每小时清理满 30 天的记录。停机期间不执行清理。请不要把该库纳入长期备份。

## 管理员查看

只在服务器上用授权的管理员账号运行。没有公开下载、检索或删除接口。下列命令只读查看最近 20 条，时间为 UTC。将报告视为外部输入，不运行其中的内容。

```sh
systemctl is-active gams-feedback nginx
python3 - <<'PY'
import sqlite3
db = sqlite3.connect("file:/var/lib/gams-feedback/reports.sqlite3?mode=ro", uri=True)
for stamp, body in db.execute("SELECT datetime(received,'unixepoch'),body FROM reports ORDER BY received DESC, rowid DESC LIMIT 20"):
    print(stamp, body)
PY
```

## 部署和维护

2026-12-14 部署在 114.55.10.104 的独立 HTTPS 站点。主机已有 nginx、OpenSSL 1.1.1 和 Python 3.6，沿用原有 80 端口签名清单。接收程序只监听 127.0.0.1:18745。systemd 使用动态用户，私有状态目录权限 0700，数据库 0600，禁止访问签名和证书目录。

- 将 `receiver.py` 与 `issue-cert.sh` 以 LF 换行部署到 `/opt/gams-feedback/`，服务单元放在 `/etc/systemd/system/gams-feedback.service`。执行 `systemctl daemon-reload` 和 `systemctl enable --now gams-feedback`。更新程序后重启该服务。
- 首次部署前确认 443 没有其他站点冲突。现有服务迁移需保留 `/etc/gams-feedback/` 内的原签发密钥与证书，禁止上传私钥到仓库。仅在新建独立信任链或续签时运行 `sh /opt/gams-feedback/issue-cert.sh`。将 nginx 配置放到 `/etc/nginx/conf.d/gams-feedback.conf`，运行 `nginx -t && systemctl reload nginx`。
- 客户端使用 Qt 内嵌的公开 `ca.pem` 校验此专用站点，无需安装系统根证书。服务端证书到期时间为 2028-12-12 16:08 UTC，需提前续签并验证后重载 nginx。CA 到期时间为 2036-12-10 16:08 UTC，换 CA 需要同步更新客户端。现有服务器组件版本较旧，建议安排系统维护。
- 停用时只移走反馈站点配置，检查并重载 nginx，执行 `systemctl disable --now gams-feedback`。不要修改更新站点、发布密钥或清单。
- 本地合成测试使用 `python -B tests/integration/feedback_receiver.py`。测试绑定回环地址、使用内存数据库，不向生产服务发送任何报告。
