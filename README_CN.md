# NOVA · Panasonic LUMIX DC-G100

[English](README.md) · [版本记录](CHANGELOG.md) · [G100 使用说明](g100/README.md#use) · [ARM 回归测试](g100/README.md#offline-ui-tests)

**v0.1.0-beta.1 面向初代 DC-G100，固件内部版本 1.31。** 这是 [MrJoshua 的 G100 移植版](https://github.com/MrJoshMurray/nova-on-g100/tree/1dce2e6c27916318be96f74f4b6643ed37189e71) 的社区分支，主要改进菜单、按键和显示稳定性。相机界面仍为英文。

| 机型 | 适用范围 |
|---|---|
| DC-G100 · 1.31 | 本次测试版。已在一台相机上启动并使用菜单，初步观察到实时胶片效果。 |
| DC-G100 · 1.30 | 保留[上游原版文件](g100/docs/TESTING-1.30.md)，未更新 1.30 应用，也未在该版本相机上测试。 |
| DC-G100D | 不适用。请参考 [G100D 项目](https://github.com/SodaPromise/nova-on-g100d)。 |

**相机显示的 `Ver 1.3` 不能区分 1.30 和 1.31。** 版本不匹配时应停止。不要混用 G100D 的安装器或固件文件。

## 这一版改了什么

- 普通关机再开机后，旧任务不再接管按键和触摸。按住 Fn1 期间如果取景中断，松开时不再打开菜单。
- 显示信息缺失时，NOVA 请求关闭菜单并把显示交还相机。
- 任意一块显示缓冲区被替换后都会重绘菜单；修正取景器末行多刷新的 64 字节。

11 项离线 ARM 回归测试通过。JPEG 成片、视频录制、LiveND 和长时间运行仍需分别验证。菜单省电黑屏是已知限制。

## 文件与使用

| 文件 | 用途 |
|---|---|
| `g100/dist/G100DLDR.BIN` | 1.31 版 NOVA 应用，不是相机固件更新文件 |
| `dist/firmware-v0.913/NOVALUTS.BIN` | 胶片色彩资源，沿用上游版本 |

在仓库根目录运行 `shasum -a 256 -c g100/SHA256SUMS` 可校验这两个文件。复制资源不等于已安装。上游方案依赖外部 USB 工具；本仓库不包含个人电脑上的兼容层。使用前请备份存储卡，阅读 [G100 说明](g100/README.md) 并确认机型。

**Fn1** 松开时打开菜单，再按关闭。方向键选择，**MENU/SET** 加载或卸下胶片，**Fn2** 返回，**DISP** 预览，半按快门退出并对焦。

**为什么 `Live LUT Off` 仍有胶片效果？** Film Shelf 选中的胶片和 Live LUT 是两项独立设置。`Off` 表示没有额外选用 Live LUT，不会关闭胶片模拟。保持 Live LUT 关闭，加载一款黑白胶片，再对同一款按 MENU/SET 卸下，即可对比。

菜单打开时若屏幕变黑，可将 `Setup → Economy → Auto LVF/Monitor Off` 调长或设为 `OFF`。如果上次启动中断，NOVA 可能主动跳过下一次启动。更多情况见[故障排查](g100/README.md#if-something-goes-wrong)。

## 贡献与许可

- [frxncyyy 与贡献者](https://github.com/frxncyyy/nova)：原版 NOVA。
- [SodaPromise](https://github.com/SodaPromise/nova-on-g100d)：G100D 移植和共享代码。
- [MrJoshua](https://github.com/MrJoshMurray/nova-on-g100)：初代 G100 移植；[riley-martin](https://github.com/riley-martin) 参与上游 1.30 测试。
- [Yuning598](https://github.com/Yuning598)：本分支 1.31 稳定性改进、ARM 回归测试和真机初测。

本项目与 Panasonic 无隶属关系。沿用 [MIT + Commons Clause](LICENSE)，禁止销售。再分发时请保留[第三方声明](THIRD_PARTY_NOTICES.md)及各项资源对应的许可。
