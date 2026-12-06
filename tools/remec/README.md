# REMEC v17

本地工具目录为 `tools/remec/v17/`。Windows x64 发布包内的 `remec.exe`、13 个插件 DLL 和原版 `remec.fgd` 放在同一目录。发布包文件名是 `remec_windows_x64.zip`，SHA-256 为 `31da343244197769058fe9092eb560025d67672afff6c231d127f6307d11c701`。[官方 v17 发布页](https://gitlab.com/merisanu.alex/remec/-/releases/v17)

## 在 GAMS 手动追加 FGD

1. 打开「工具 → 配置 GAMS… → 游戏配置 → 游戏」。
2. 在「游戏定义文件（.fgd）」旁点「添加…」，选择 `tools/remec/v17/remec.gams.fgd`，再点「应用」。保留当前游戏的 FGD。
3. 在实体类别中查找 `remec_slip_ramp`、`remec_delayed_teleport` 或 `remec_auto_reset_switch`。

`remec.gams.fgd` 是原版 `remec.fgd` 的 UTF-8 副本，实体定义内容相同。官方 Windows 包提供的原版文件使用 UTF-16。

## 对地图副本做预处理

先把 Valve 220 格式的 MAP 复制到独立构建目录，命名为 `level.remec.map`。在项目根目录用 PowerShell 运行下列命令，路径按本机环境填写。第二个参数 `jack` 用于 J.A.C.K./Hammer 格式，TrenchBroom 的源图使用 `tb`。最后一个参数填写包含游戏子目录的 Half-Life 安装根目录。

```powershell
& '.\tools\remec\v17\remec.exe' 'F:\GoldSrc_AI_Map_Studio\build_qa\remec-compile\level.remec.map' jack 'F:\Steam\steamapps\common\Half-Life'
```

预处理成功后，将同目录生成的 `level.map` 作为 CSG 的输入。当前 GAMS 的 F9 流程使用打开的地图启动常规编译。如果需要在 GAMS 编译，打开生成的 `level.map` 后再按 F9。后续修改机关参数时回到含有 `remec_*` 实体的源图。使用 SlipRamp 时，按该插件说明选用支持自定义碰撞形状的编译器，并另测滑坡行为。[REMEC 用法](https://gitlab.com/merisanu.alex/remec) · [SlipRamp 说明](https://gitlab.com/merisanu.alex/remec/-/blob/master/src/plugins/SlipRamp/SlipRamp.md)
