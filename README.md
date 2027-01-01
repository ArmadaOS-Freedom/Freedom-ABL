# Freedom ABL

Freedom ABL（FABL）是联想拯救者 Y700 五代（TB323FU，`lenovo,baldur`）的独立图形启动菜单，基于 [OpenABL](https://github.com/OpenHandheldCollective/OpenABL) 开发。它保留原厂 ABL，让 Android 继续使用原厂启动路径，让 Freedom Linux 使用 kShimC 的 ARM64 原生入口。

![FABL 主菜单，左侧为 Android 和 Linux 启动选项，右侧为设备信息](docs/menu.png)

*五代屏幕布局的模拟器预览，设备信息为样例数据。*

## 启动方式

原厂 ABL 从 `efisp` 加载 FABL。菜单和入口共用现有的 3 MiB 分区，Linux 文件保存在独立的 `ARMADA_BOOT` 分区。

- **启动 Android** 将控制权交回原厂启动流程。
- **启动 Linux** 从 EXT4 读取构建时选定的 BLS 条目，核对 Freedom 签名清单、内核、initramfs、设备树和部署绑定。FABL 根据最终内存图更新设备树副本，退出 UEFI 启动服务，再由 kShimC 的 `arm64_boot_linux` 跳转到 Linux Image。

在运行 2.0.11.043 固件的 TB323FU 上，菜单第 13 号 BLS 配置已启动 Freedom Linux，挂载机身 Btrfs 根分区，进入对应的 OSTree 部署和 Gamescope 会话。选择 Linux 使用了配对的 USB 控制端。

**这是面向开发者的源码版本。** 固件入口和存储布局与设备配置绑定。仓库不提供通刷镜像、原厂固件或设备备份。默认构建只检查启动文件与内存布局，选择 `boot` 模式才会编入内核跳转代码。

测试启动会跳过更新确认、根分区自动扩容和自动恢复服务。具体参数见[构建模式](docs/build.md#构建模式)。

## 开发

提交改动前请阅读[ArmadaOS Freedom 贡献指南](https://github.com/ArmadaOS-Freedom/armadaos-freedom/blob/main/CONTRIBUTING.zh-CN.md)和[本仓自审与验证指引](AGENTS.md)。

在 Linux 上安装 Bash、Make、C 编译器、Python 3 和 `cryptography>=40` 后，可运行离线测试。测试使用模拟输入和临时密钥，无需连接平板。

```sh
make test
```

[构建说明](docs/build.md) 介绍菜单预览、板级输入、检查版和启动版的区别。

| 目录 | 内容 |
| --- | --- |
| [menu](menu) 和 [theme](theme) | OpenABL 菜单基线、双帆主题、字体和布局 |
| [entry](entry) 和 [port](port) | EFI 入口、五代显示和按键接口 |
| [src/efi](src/efi) | Android 启动状态、分区绑定和启动策略 |
| [device](device) | 双系统菜单、USB 控制、签名文件读取和 ARM64 交接 |
| [check](check) | 离线主机测试、板级测试、内存与设备树检查、最终入口指令核对 |

## 许可与致谢

FABL 按 [GNU GPL v3](LICENSE) 发布。原生启动代码中标记为 `GPL-3.0-only` 的文件仅适用第 3 版。OpenABL 菜单基线、五代适配和第三方组件各自遵循文件中的 SPDX 声明及附加许可。

感谢 [Open Handheld Collective 和 OpenABL 贡献者](menu/CREDITS.md)、[kShimC](https://github.com/sunflower2333/kShimC) 和 [ArmadaOS Freedom](https://github.com/ArmadaOS-Freedom/armadaos-freedom) 的工作。

OpenABL 的[许可说明](menu/LICENSES.md)和[第三方许可文本](LICENSES)随源码保留。[Monocypher](deps) 的双许可见文件头。菜单使用[霞鹜文楷](https://github.com/lxgw/LxgwWenKai)，字体许可见 [OFL](LICENSES/LXGW-WenKai-OFL.txt)。
