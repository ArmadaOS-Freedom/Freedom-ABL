# 构建 FABL

## 主机测试

在 Linux 上运行 `make test`。需要 Bash、GNU Make、GCC、Python 3 和 Python 包 `cryptography>=40`。测试覆盖启动策略、Android 启动状态、USB 配对签名及选择顺序。所有测试文件写入临时目录，不访问平板。

`make -C src test` 调用同一套测试，并为启动策略和 Android 状态测试启用 ASan、UBSan。需要板级输入的测试随下文的 `build` 命令运行。

通过 USB 查询启动结果时，`fablctl status` 和 `fablboot` 会根据返回阶段或固件提供的模式区分 `signed_disk_check` 和 `signed_disk_boot`。早期失败且无法确定模式时，`operation` 为 `unknown`，原始阶段和 EFI 状态码保留。

也可以使用已准备好的 Linux 工具链镜像。以下命令均从仓库根目录以普通用户运行。`FABL_IMAGE` 指向本地 Docker 镜像，镜像需要提供 Bash 和上述工具，可将 Python 环境放在 `/opt/venv`。构建容器不联网。

```sh
export FABL_IMAGE=your-local-toolchain
bash check/container.sh test
```

## 菜单预览

预览使用模拟的设备信息。镜像还需要 GNU coreutils、findutils、patch、zlib 开发文件和 Python 包 fonttools。在仓库外创建输入目录，按以下名称准备文件。目录项可以是指向本机依赖的符号链接。

| 名称 | 来源 |
| --- | --- |
| `microui/` | [rxi/microui](https://github.com/rxi/microui/tree/0850aba860959c3e75fb3e97120ca92957f9d057)，需包含 `src/microui.c` |
| `tiny/` | [LVGL tiny_ttf](https://github.com/lvgl/lvgl/tree/7f07a129e8d77f4984fff8e623fd5be18ff42e74/src/libs/tiny_ttf)，需包含 `stb_truetype_htcw.h` |
| `WenKai.ttf` | 霞鹜文楷 Regular，使用与 kShimC 相同的字形文件。字体和头文件摘要见 [theme.sh](../theme/theme.sh) |

```sh
export FABL_DEPS="$HOME/fabl-inputs"
FABL_OUT="$PWD/out-preview" bash check/container.sh preview
```

每次指定一个尚不存在的输出目录。打开 `out-preview/layout/1904x3040-r90-ZhHans-night/1904x3040-r90-menu-view.png` 即可查看五代横屏菜单。`layout/report.json` 包含两种分辨率、中英文、昼夜主题和不同焦点下的排版结果。

## TB323FU 启动程序

板级构建针对已有 Freedom 安装。它同时核对第 12 和第 13 号 BLS 条目，再将指定条目编入菜单。分区几何、文件长度、固件接口和内核格式都与这一版适配有关。更换固件或重新分区后，需要重新核对这些条件，单独填写 UUID 无法完成移植。

工具链还需提供 Git、tar、GCC 的 ASan 和 UBSan 运行库、Clang、LLD、LLVM 工具、GNU binutils 和支持 AArch64 的汇编器。准备以下额外输入。

| 名称 | 内容 |
| --- | --- |
| `oabl/` | [OpenABL v1.3](https://github.com/OpenHandheldCollective/OpenABL/tree/e0d7281b323d4c6797382e752a86a1a5bdab4b4a) Git 仓库 |
| `edk/` | [Qualcomm edk2](https://git.codelinaro.org/clo/la/abl/tianocore/edk2) Git 仓库，需包含提交 `aef4e86045bd151a54d33bab8ae5e8e62462a8f4` |
| `fsedk/` | 主机测试使用的 [EDK II 头文件树](https://github.com/miner7222/gbl_root_baldur/tree/ff2a5e2cf71541a23141a9b4d8cd8e8ebe34f340/submodules/uefi/edk2) |
| `freedom/` | [Freedom 源码根目录](https://github.com/ArmadaOS-Freedom/armadaos-freedom)，含 `devices/lenovo-tb323fu/boot/kshim-success-source`。所用源文件摘要见 [native_window.sh](../device/native_window.sh) 和 [native_entry.sh](../device/native_entry.sh) |
| `bearssl/` | BearSSL 源码，提交 `7bea48e5e850ab4cafbe68d3765cdaba13a86d6f` |
| `e2tools/wrappers/debugfs` | 可在容器中执行的 e2fsprogs `debugfs`。构建脚本使用只读的 `-R cat` 提取启动文件 |
| `trusted.pub` | Freedom 的签名验证公钥，来自 `system_files/etc/pki/containers/armadaos-freedom.pub` |
| `control.pub` | 在 Windows 上运行 `python device/fablctl.py pair --pair-dir <新目录>` 生成配对密钥。只将 32 字节的 `control.pub` 复制到输入目录，`host.dpapi` 留在原配对目录 |

[构建脚本](../src/tests/pinned.sh) 从两个 Git 仓库导出固定版本。[菜单构建](../theme/theme.sh) 在临时目录中叠加 OpenABL 协议头，再用本仓的 [OpenAblMenuHost.h](../menu/Abl/QcomModulePkg/Include/Protocol/OpenAblMenuHost.h) 提供电池状态接口。两个上游工作树均以只读方式挂载。

kShimC 的 [libfdt](../deps/libfdt) 随源码提供，保留各文件原有的双许可。构建时将它与菜单使用的 EDK II FdtLib 分开链接。

### 本地配置

以下材料保存在 `FABL_DEPS` 下，由构建容器只读挂载。使用同一台设备、同一次部署的已核对备份。

- `stock.efi` 为该固件的原厂 LinuxLoader，供入口匹配使用。
- `boot-head.bin`、`data-head.bin` 分别是启动 LUN 和数据 LUN 开头含 GPT 的 6 个 4096 字节扇区。
- `boot.img` 是 1 GiB 的 `ARMADA_BOOT` EXT4 分区副本，区别于 Android 的 `boot_a`。
- `root-superblock` 为 `ARMADA_ROOT` 偏移 64 KiB 处的 4096 字节 Btrfs 超级块。
- `profile.json` 使用[空白模板](profile.example.json)。`gpt_sha256`、`boot_image_sha256` 和 `root_superblock_sha256` 分别绑定上述分区输入。`boot_uuid` 和 `root_uuid` 是文件系统 UUID。`tree12/13` 取自相应 BLS 的 OSTree 启动路径，`commit12/13` 是实际部署提交。两个代号对应旧更新记录的 `target` 和 `expected`。文件摘要按 [freedom12.py](../device/freedom12.py) 和 [freedom13.py](../device/freedom13.py) 中的路径逐项核对。

### 构建模式

```sh
FABL_OUT="$PWD/out-check" bash check/container.sh build
FABL_BLS=13 FABL_NATIVE_MODE=boot FABL_OUT="$PWD/out-boot" bash check/container.sh build
```

默认构建 BLS 13 的 `check` 版。它在文件、签名和内存核对完成后返回 `ARM64_DATA_CHECKED`。`boot` 模式增加内核搬移、最终设备树、`ExitBootServices` 和 ARM64 跳转。BLS 12 使用恢复入口，BLS 13 使用主部署。

两个条目的 `boot` 版都用于测试。[内核命令行](../device/freedom12.py) 通过 `systemd.mask=` 在本次启动中屏蔽以下服务。

| 服务 | 影响 |
| --- | --- |
| `armada-update-confirm.service` | 保留待确认的部署切换记录，进入桌面不会自动确认更新 |
| `armada-edl-root-grow.service` | 跳过根分区自动扩容 |
| `armada-linux-recovery.service` | 跳过自动恢复服务，仍可在构建时选择 BLS 12 |

为便于定位启动故障，内核命令行还包含 `ignore_loglevel`、`systemd.show_status=yes` 和 `rd.systemd.show_status=yes`。这些参数只作用于本次 Linux 启动，不修改磁盘上的 BLS 条目。

### 构建产物

构建结果包含入口、菜单、触屏驱动、签名、布局预览和供本机验证的 `efisp-v01.bin`。每次构建生成新的封装签名，因此比较菜单代码时应核对 `FABL.EFI`，整包完整性则以当次 `build.json` 为准。构建过程不写入设备。

仓库根目录的 `out/` 和 `out-*/` 由 Git 忽略。构建报告包含分区、部署和配对公钥的摘要。反馈问题时只摘录相关错误，避免上传整个输出目录。
