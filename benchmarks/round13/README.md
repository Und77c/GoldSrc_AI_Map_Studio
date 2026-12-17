# 第十三轮复测

在 Windows 上用 MSVC 2022、Qt 6.8.1 和 Ninja Release 构建测试目标。使用仓库已有依赖与合成素材。以下命令从仓库根目录运行。本轮的 CMake 配置保存在 `build_qa/round13/build.cmd`。

```powershell
$q = "$pwd/build_qa/round13"
& "$q/build.cmd"
$env:PATH = "$pwd/.deps/bin;$env:PATH"
$env:QT_PLUGIN_PATH = "$pwd/.deps/plugins"
$env:QT_QPA_PLATFORM = "windows"
$env:QT_FORCE_STDERR_LOGGING = "1"
$exe = "$q/clean/gams_ui_tests.exe"
$test = "--gtest_filter=ViewPerformance.VulkanAnimatedCrowd"
& $exe $test
$env:GAMS_ANIMATED_STRESS = "1"
foreach ($i in 1,2,3) {
    & $exe $test *> "$q/repeat-$i.log"
    $env:GAMS_ANIMATED_SELECTION = "1"
    & $exe $test *> "$q/repeat-selected-$i.log"
    Remove-Item Env:GAMS_ANIMATED_SELECTION
}
$env:GAMS_ANIMATED_DIRECT = "1"
& $exe $test
$env:GAMS_ANIMATED_SELECTION = "1"
& $exe $test
Remove-Item Env:GAMS_ANIMATED_SELECTION,Env:GAMS_ANIMATED_STRESS,Env:GAMS_ANIMATED_DIRECT
```

默认的小场景核对精确合成、交互混合和开关纹理合批时的画面。压力模式逐帧使用 `workshop_fan.mdl` 和 `beacon.spr` 的独立副本。直接显示模式在常规采样后另开测试窗口，检查连续 32 帧与返回离屏后的画面，不计入耗时表。

## 数据

- [逐帧记录](samples.csv)中每组每轮先预热 20 帧，再记录第 20 至 119 帧。每帧先测同步渲染，再单独测一次点选。时间列单位均为毫秒。`record_ms`、`finish_ms` 和异步 `gpu_ms` 来自渲染器内部，不应累加。旧版选中场景的 CPU 合成只计入外部 `render_ms`。
- [分位数](summary.csv)按程序和场景合并三轮，升序取第 150 和 285 项。[画面摘要](images.csv)对每轮第 0、30、60、90 帧的整幅 RGB32 原始字节计算 SHA-256。
- `base` 是加入测试的原工作区，`new` 是最终版。`selectedBase` 是已经实现首轮合批、尚未实现精灵高亮的中间版，`selectedNew` 是最终版。前两版测试程序在本机 QA 目录的 `clean/base.exe` 和 `clean/mid.exe`。中间版选中测试最后的单平面回读断言按预期失败，保留了失败前的完整采样。所有压测画面均来自同一台 RTX 5070。
