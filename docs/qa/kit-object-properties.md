# 实体仓库双击打开对象属性 · 2026-12-22

## 操作和效果

在仓库的「实体关联图」双击实体，直接打开「对象属性」。完整卡片、只显示编号的缩略卡片都支持。单击仍然高亮关联。想放大画布可以滚动滚轮。

内置计时器中的开始按钮使用中文 Counter-Strike FGD，窗口显示名称、目标、速度、标志和其他字段。

![计时器开始按钮的对象属性](kit-object-properties-button.png)

合成点实体 env_snow 可用同一窗口修改角度。

![点实体的对象属性](kit-object-properties-snow.png)

仓库中只修改组合副本。「可见组」页提示放到地图后再设置。点「确定」会验证整份组合。验证失败可在原窗口修正，点「取消」不写入修改。

## 实测

Windows x64，基于 3c8c9b9 和工作区已有改动。使用 MSVC 2022 19.44、C++20、Qt 6.8.1 Widgets、Ninja Release、GoogleTest 1.15.2。数据来自内置计时器、加血板、合成点实体、合成房间及临时实体仓库。

| 界面缩放 | 通过 | GoogleTest 用时 | 本机记录 |
| --- | --- | --- | --- |
| 100% | 22/22 | 12.306 秒 | [日志](../../build_qa/kit-object-properties/tests.log) · [XML](../../build_qa/kit-object-properties/tests.xml) |
| 150% | 22/22 | 13.470 秒 | [日志](../../build_qa/kit-object-properties/scale150/tests.log) · [XML](../../build_qa/kit-object-properties/scale150/tests.xml) · [按钮](../../build_qa/kit-object-properties/scale150/kit-button-properties.png) · [点实体](../../build_qa/kit-object-properties/scale150/kit-snow-properties.png) |

- 在 245 个实体的整套计时器中，单击开始按钮后双击缩略卡片，直接进入 objectProperties。核对 func_button、kz_start_button、智能字段、Yaw、类信息、标志和可见组。改变标志后取消，无撤销记录，画布比例保持不变。
- 双击 env_snow 的完整卡片，错误 origin 被拒绝，修正后设置 Yaw 为 90° 并勾选标志 1。一次撤销后可以重做。核对放置副本的 angles、spawnflags 和原始坐标，没有将未编辑的默认名称写入副本。临时仓库原件和目标 MAP 字节不变。
- 双击加血板中的 func_door，修改 dmg 后撤销、重做、另存、更换前缀并放置。核对内部连线和参数。
- 相关专项覆盖地图原有属性窗口、FGD 字段和缺省值、坐标精度、标志、可见性、颜色、资源路径及关联图编辑。英、日、韩、俄四份资源均能解析，已移除旧窗口标题并添加可见组说明。

## 构建和复现

修改接口期间的[初次构建](../../build_qa/kit-object-properties/build.log)混用了旧调用方与新声明，出现 chooseEntityKit 链接错误。重新编译调用方后[构建通过](../../build_qa/kit-object-properties/check.log)。[三个仓库用例](../../build_qa/kit-object-properties/first.xml)通过，再次[构建验证](../../build_qa/kit-object-properties/verify.log)后运行表中两轮专项。保留[配置日志](../../build_qa/kit-object-properties/config.log)和[本机测试版（已清理）](refine-1224.md#archive-kit-object-properties)，测试版 SHA-256 为 `F763FFD37F7EE8F4470366618320853BE74294E6FCC912D42D2ECF9F0A6F9196`。

在 VS 2022 x64 开发者 PowerShell 从项目根目录运行，使用新的独立目录。

```powershell
$b='build_qa/kit-object-properties-repeat'
New-Item -ItemType Directory -Path "$b/tmp" | Out-Null
$env:TEMP=$env:TMP="$pwd\$b\tmp"
$env:VSLANG='1033'
$env:Path="$pwd\.deps\bin;$env:Path"
$env:QT_PLUGIN_PATH="$pwd\.deps\plugins"
$env:QT_QPA_PLATFORM='windows'
$env:QT_FORCE_STDERR_LOGGING='1'
cmake -S . -B $b -G Ninja -DCMAKE_BUILD_TYPE=Release "-DCMAKE_CXX_FLAGS_RELEASE:STRING=/O2 /Ob2 /DNDEBUG /utf-8" "-DCMAKE_PREFIX_PATH=$pwd/.deps" "-DGAMS_GTEST_SOURCE=$pwd/.deps/googletest-1.15.2" "-DGAMS_QSB=$pwd/build_qa/view-api-compare-1210/tools/bin/qsb.exe" "-DGAMS_VULKAN_HEADERS=$pwd/build_qa/vulkan-preview/deps/Vulkan-Headers-1.3.296/include" -DBUILD_TESTING=ON
cmake --build $b -j 8 --target gams gams_ui_tests -- -k 0
foreach ($scale in '1','1.5') {
    $env:QT_SCALE_FACTOR=$scale
    $env:GAMS_LAYOUT_SCREENSHOTS="$pwd\$b\scale-$scale"
    New-Item -ItemType Directory -Path $env:GAMS_LAYOUT_SCREENSHOTS | Out-Null
    & "$b/gams_ui_tests.exe" '--gtest_filter=EntityLibraryGraph.*:EntityGraphSaveLibrary.*:EditorLayoutTest.EntityGraphEditsCardRefreshesLinksAndUndoesOnlyDialogChanges:EditorLayoutTest.ObjectPropert*:EditorLayoutTest.FgdPropertiesFollowClassAndCommitOnlyEditedValues:EditorLayoutTest.PropertySourceFollowsClickedFieldAndClassWithoutEditingMap:EditorLayoutTest.ReportFiltersLocatesHidesAndEditsWorldAtomically:EditorLayoutTest.UnnamedSpawnFlagsKeepHighBitsAndUntouchedDefaults' "--gtest_output=xml:$b/scale-$scale/tests.xml"
}
```

## 限制和未验证项

未逐语言验收界面，未在仓库内逐一验证资源浏览器。Qt 部署工具提示缺少 .deps/translations/catalogs.json。未使用真实地图，未启动游戏或 HLDS，未运行完整回归，未打包发布。表中为实测耗时，未估算性能收益。

## 清理

按[本轮清单](../../build_qa/kit-object-properties/cleanup.csv)核对独立 QA 目录内的编译中间文件、缓存和重复截图。保留测试版、依赖、报告、截图、日志和 XML。

编译器退出后清理最后 11 个临时 DLL。本轮共清理 515 个文件，按文件长度实测释放 613,081,274 字节（584.68 MiB）。清单内残留 0 项，测试版 SHA-256 不变，报告引用的 15 个文件均可读取。
