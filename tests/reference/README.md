# 100 Hz 移动参考夹具

默认测试直接读取 cs-pm-100hz.csv。每行给出用例、tick、输入方向、GoldSrc 偏航角、跳蹲按键，以及移动函数返回的位置、速度、着地标记、蹲姿 Hull、体力计时和眼高。位置与速度使用 GoldSrc 坐标和单位。十组输入各有 190 个 10 ms 命令。测试同时运行当前规则与 P3.2 规则，误差阈值只约束校准配置。

参考数据由独立 Win32 程序加载本机 CS 1.6 的 mp.dll，通过公开的 GetEntityAPI 获取 pfnPM_Init 和 pfnPM_Move。程序提供确定性的解析碰撞回调，分别表示平地、侧墙、16 u 台阶和斜率 1:2 的坡。没有网络帧、武器速度切换或服务器插件。它验证游戏 DLL 的移动计算，以及 GAMS 在等价 BSP 半空间上的移动。完整 GoldSrc 引擎的 BSP 扫掠仍需独立对照。

采集时使用 MSVC 2022 Win32、已存在的本地 Half-Life SDK 头文件，以及 SHA256 为 `f0ccf7e62c9cacdb6df82f4fdc67a05ae3b43378a42153e3b35f07a5ae11b321` 的 mp.dll。副本缺少产品版本元数据，以文件哈希标识。连续两次采集的字节完全一致。CSV 的 SHA256 为 `bdb51fc8d2428d4b1b543cea6cfd75195ec9326a97c713712ae17370c366bd8d`。

默认构建无须 SDK 或游戏 DLL。手工重新采集时将 GAMS_HLSDK_ROOT 指向现有 SDK 根目录，设置 GAMS_CS_DLL 为已有 32 位 DLL 的绝对路径。以下命令在项目根目录的 PowerShell 中运行。最后一条命令按原始字节写入独立 QA 输出。

```powershell
cmake -S tests/reference -B build_qa/p33/reference -G "Visual Studio 17 2022" -A Win32 "-DGAMS_HLSDK_ROOT=$env:GAMS_HLSDK_ROOT"
cmake --build build_qa/p33/reference --config Release
python -c "import os,pathlib,subprocess; p=pathlib.Path('build_qa/p33/recapture.csv'); p.write_bytes(subprocess.check_output(['build_qa/p33/reference/Release/cs_pm_capture.exe',os.environ['GAMS_CS_DLL']]))"
```

主要源码对照是固定提交的 ReGameDLL_CS 服务端兼容路径。PM_WalkMove 的引擎回调决定台阶去向，PM_Duck 决定 Hull 切换，PM_Jump 调用高速限制并更新体力。增强构建可以通过 sv_enablebunnyhopping 放开高速限制，通过 sv_autobunnyhopping 改变持续按键行为。CS16Client 用于核对客户端预测的共享移动逻辑。两项参考均未作为运行依赖引入。[ReGameDLL_CS 服务端源码](https://github.com/rehlds/ReGameDLL_CS/blob/1f16a7f25c14225931f8df1abc51f68d18ded839/regamedll/pm_shared/pm_shared.cpp) · [FWGS 客户端源码](https://github.com/FWGS/cs16-client/blob/4120cba6ca205bed0e0b5e02a9ed51e08d73b080/pm_shared/pm_shared.cpp)
