# 项目文件与构建目录

`Project::open` 读取 `project.gams`，相对路径以项目文件所在目录为基准。`Project::create` 通过同目录临时文件创建项目，已有同名文件时返回错误。

`newWorkspace` 在项目的 `build_qa` 或 `build_release` 下创建独立任务目录。项目根和输出目录都受游戏目录检查约束。例如已有的 `build_qa` 内含 `liblist.gam` 时，将返回 `build.path`，不会在里面新建任务。另有输出目录链接和源文件位置检查。

用 `gams_tests --gtest_filter=Project.*` 验证。测试在临时目录写入合成标记文件。
