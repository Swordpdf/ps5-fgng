# FGNG 1.0.0 简体中文版

[下载中文 ELF](https://github.com/lzq960605/ps5-mvfg-zh/raw/refs/heads/main/dist/ps5-fg-ng-1.0.0-zh-CN.elf) · [SHA-256 校验值](dist/SHA256SUMS.txt) · [构建记录](https://github.com/lzq960605/ps5-mvfg-zh/actions/runs/50649534813) · [上游英文说明](README.en.md)

FGNG 使用游戏提供的运动矢量和深度数据，在真实帧之间生成过渡帧。此版本基于 [Swordpdf/ps5-fgng 的 main 分支](https://github.com/Swordpdf/ps5-fgng/tree/d0417f5a06980b3cebbaa4f03237d4f064930f72)，面向 PS5 和 PS5 Pro 的 GTA VI **01.002.001**，包含 MOTION 和 AMD FSR 3.1 两种插帧算法。LSFG 4.0 在上游单独维护，本次构建未包含。

## 上游项目介绍

FGNG 由 bsk193 和 Sword 开发，延续 ps5-mvfg。MOTION 利用游戏的运动矢量和深度信息，另一种算法使用 AMD FidelityFX FSR 3.1。两种算法可以在游玩时切换。界面遮罩让 HUD 和菜单沿用真实帧，减少插帧时文字和图标的重影。

帧率统计、帧时间曲线和 VRR 支持用于观察输出节奏。玩家可以在游戏暂停菜单或同一局域网的手机上调整参数。上游还提供 PS5 Pro 的 PSSR 设置、视野和动态模糊选项，以及单独的 LSFG 4.0 版本。

![上游 FGNG 项目横幅](docs/readme/banner.png)

[上游完整介绍与演示](README.en.md) · [中文发行版下载](https://github.com/lzq960605/ps5-mvfg-zh/releases/tag/v1.0.0-zh-CN)

## 中文界面

| 页面 | 内容 |
| --- | --- |
| FGNG 设置 | 9 个分组、48 项设置及简短说明，含帧率、超分、界面遮罩和低延迟选项 |
| FGNG 画质 | 画质标题、55 条说明、保存和恢复提示。上游未分配文字键的项目仍可能留空 |
| 手机和电脑网页 | 76 项设置，包括 28 项高级参数。保留原始配置键和可展开的英文技术说明，方便对照排查 |

诊断日志、图片内文字及部分屏幕提示沿用上游语言。图片和演示见[原版介绍](README.en.md)。本分支未在 PS5 上验证中文字形、换行或实际帧率。

## 使用说明

- **60 Hz 屏幕**可选 30 → 60。**120 Hz 屏幕**可选 40 → 120 或 60 → 120。目标输出取决于游戏帧率、显卡负载及屏幕支持。
- 在暂停菜单中打开 **设置 → FGNG 设置**。带“下次启动”标记的变更需重启游戏。自定义的设置优先于预设。
- 在 **工具 → 手机设置二维码** 中查看网页入口。同一局域网内的手机或电脑可使用电视上显示的六位密钥解锁修改。请勿公开密钥。
- 从旧版 ps5-mvfg 迁移时，先从自动加载列表移除旧版并重启主机，避免同时运行两版。请备份已有配置。
- 反馈问题时请注明主机型号、游戏版本、屏幕刷新率和复现步骤。分享诊断文件前请检查个人信息。

## 构建和致谢

[构建工作流](.github/workflows/zh.yml) 使用 Linux、PS5 Payload SDK v0.50 和上游指定的 PSBC 编译器。仓库中的 ELF 来自中文源码提交 7a75059。后续工作流产物可在 Actions 下载，仓库内的文件需单独更新。

感谢原作者 [bsk193](https://github.com/bsk193) 和 [Sword](https://github.com/Swordpdf)，以及 arctco、VibePorter、ZiZc3 与其他贡献者。[原始署名](README.en.md#credits) · [技术参考](docs/REFERENCE.md) · [GPL-3.0-or-later](LICENSE) · [Ubuntu 字体许可](assets/card_glyphs.LICENCE.txt)

