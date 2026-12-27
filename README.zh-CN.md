# TB376FC UniXNU UEFI 固件（`uefi-tb376fc`）

[English](README.md) | 中文

本项目为 **联想小新 Pad Pro 13（TB376FC / 高通骁龙 8s Gen 4 `SM8735P`）** 提供用于引导 **UniXNU**（iPadOS 27.0.1 / `24A446`，`arm64e`）的开源 EDK2 / Project Mu UEFI 固件平台包、`Mu_Basecore` 补丁以及两遍（two-pass）确定性构建工具。

本仓库**仅包含源代码、EDK2 构建描述文件、补丁与验证脚本**，不包含任何高通、联想或 Apple 专有二进制文件，与设备板级仓库 [**`UniXNU-tb376fc`**](https://github.com/KremeCN/UniXNU-tb376fc) 配合使用。

> [!WARNING]
> **实验性固件，请勿刷入启动分区**
> 本固件仅供在联想小新 Pad Pro 13（`TB376FC` / `SM8735P`）上通过 `fastboot boot` 进行内存启动。**切勿**将最终组装的单文件 `boot.img` 刷入 Android `boot_a` / `boot_b` 分区，测试前请先做好设备数据备份。

## 架构与核心特性

- **两遍（two-pass）构建与 SEC 契约校验（`MinimalSecEntry.S`、`GopCpuSec.c`、`MinimalDxeLayout.c`）**：
  - 在访问内存或写入 `VBAR_EL1` 之前，严格校验 EL1 入口状态（MMU/缓存关闭、`DAIF` 屏蔽）、上下文指针对齐，以及引导栈、固件卷、FDT、initrd 与 ABL 显示帧缓冲之间的无重叠边界。
  - 采用校验失败即终止的两遍构建，将最终 PE32+ 入口 RVA 与镜像大小固化进定长 ARM64 机器指令（`MinimalSecContractStart..MinimalSecContractEnd`），并校验平铺（非嵌套）固件卷（FV）与 FFS 文件校验和及 SEC PE32 镜像标识。
- **4.5 GiB 高位 DRAM 系统内存扩展（`HighDramWindowDxe`）**：
  - 在非破坏性边界读写校验通过后，将 `[0x8c0000000, 0x9e0000000)`（`4.5 GiB` WB 系统内存）映射并注册进 UEFI GCD 内存空间，为 `DarwinBoot` 提供位于 `0x8c0004000` 的对齐 `1 GiB` XNU 加载窗口，同时为压缩的 `MH_FILESET` 内核与附加组件（Addon）载荷提供 `3.5 GiB` 自顶向下分配的 `BootServicesData` 空间。
- **尾部 FAT32 ESP 与 FDT Initrd 发现驱动（`TrailingPayloadDiskDxe`）**：
  - 识别 `UniXNU-tb376fc` 中 `DynamicBoot` 跳板写入的 `TB376FCPAYLOAD1` 载荷描述符，定位启动镜像末尾的 48 MiB FAT32 EFI 系统分区（ESP），同时兼容标准 `/chosen/linux,initrd-*` FDT 内存区间，向 `DiskIoDxe` + `EnhancedFatDxe` 暴露 `EFI_BLOCK_IO_PROTOCOL`。
- **板级图形控制台、按键输入、系统复位与菜单检查器**：
  - `GopConsoleDxe`：基于 ABL 已初始化的内屏扫描输出缓冲区，提供分辨率为 `3504 × 2190` 的 BGRX 线性帧缓冲（`EFI_GRAPHICS_OUTPUT_PROTOCOL`）与 `SimpleTextOut` 文本控制台。
  - `SpmiKeypadDxe`：轮询 PMK8550 SPMI `PON` / `GPIO6` 硬件音量加、音量减与电源键（`EFI_SIMPLE_TEXT_IN_PROTOCOL`）。
  - `PsciResetDxe`：ARM64 PSCI SMC 系统重启与关机运行时驱动（`EFI_RESET_ARCH_PROTOCOL`）。
  - `InspectorPluginDxe`：交互式 `UniXNU` 引导菜单硬件与协议状态检查卡片。
- **路径无关的可复现构建（`tools/build_uefi.py`）**：
  - 在隔离临时目录中准备 `Mu_Basecore@64f4789` + `patches/mu_basecore/0001..0003` 以及 `UniXNUPkg` / `DarwinBootPkg`（不修改任何输入源码工作树），通过 `GenFw --zero` 清除 PE32+ CodeView 调试主机路径与时间戳，检查最终二进制确保零主机路径残留，并支持在两个独立目录中重复构建以逐字节比较产物及核对 SHA-256 摘要（`--verify-determinism`）。

## 快速开始

### 1. 递归克隆子模块并运行主机端测试

```bash
git clone --recurse-submodules https://github.com/KremeCN/uefi-tb376fc.git
cd uefi-tb376fc

# 运行仓库卫生检查
python3 -B tools/check_hygiene.py

# 运行全部 7 项主机端测试（卫生检查、补丁 --fuzz=0 预检、ASan+UBSan C11 单测、SEC 契约测试）
python3 -B tools/test.py
```

### 2. 构建确定性 UEFI SEC 与 DXE 固件卷

Linux 构建前置依赖：Python 3.11+、Clang/LLD/LLVM（`clang`、`ld.lld`、`llvm-nm`、`llvm-ar`、`llvm-objcopy`）、GCC/G++ + `make` + `uuid-dev`（用于编译 EDK2 `BaseTools` C 工具）、GNU `patch`，以及一份 `UniXNU@7b12379` 源码工作树（若尚未打补丁，可将 `UniXNU-tb376fc` 置于同级目录或显式传入 `--unixnu-patches-dir /path/to/UniXNU-tb376fc/patches/unixnu`）。

```bash
python3 -B tools/build_uefi.py \
  --unixnu-root /path/to/UniXNU \
  --out-dir /tmp/tb376fc-uefi \
  --verify-determinism
```

输出产物位于 `/tmp/tb376fc-uefi/`：

- `TB376FCMinimalSec.efi` —— 两遍构建的 AArch64 SEC PE32+ 镜像
- `TB376FC_MINIMAL_DXE.fd` —— `5,242,880` 字节（`5 MiB`）UEFI SEC + DXE 固件卷
- `uefi-build-manifest.json` —— 脱敏后的 SHA-256 与 SEC 契约校验清单

随后将生成的 SEC 镜像与 DXE 固件卷分别通过 `--uefi-sec` 与 `--uefi-fd` 传给 `UniXNU-tb376fc/tools/pack.py` 完成启动镜像组装（完整参数见 [`UniXNU-tb376fc` 构建指南](https://github.com/KremeCN/UniXNU-tb376fc/blob/main/docs/build-guide.md)）。

## 仓库目录结构

| 路径 | 说明 |
|---|---|
| `Platforms/Lenovo/TB376FCPkg/` | TB376FC SEC、DXE Core 入口、4.5 GiB High-DRAM GCD 驱动、尾部 FAT32 载荷磁盘、GOP 控制台、SPMI 按键、PSCI 复位与引导菜单检查器 |
| `Resources/Configs/TB376FC.toml` | 板级固件卷与 Android v4 启动镜像布局元数据 |
| `Mu_Basecore/` | 固定版本的上游 Microsoft Project Mu `mu_basecore`（`64f4789`）Git 子模块 |
| `patches/mu_basecore/` | 严格匹配补丁（`--fuzz=0`）：PrePi HOB/FwVol 加固、Arm `CpuDxe`/`TimerDxe` 及 `DxeCore` RAM 追踪与安全退出（[README](patches/README.md)） |
| `tools/` | `build_uefi.py`、`test.py` 与 `check_hygiene.py` |
| `tests/` | 主机端 ASan+UBSan C11 单元测试（`test_minimal_dxe_layout.c`、`test_cpudxe.c`、`test_timerdxe.c`）与 Python 单元测试（`test_sec_contract.py`、`test_check_hygiene.py`） |

## 法律声明

本项目为独立的开源固件适配项目，与 Apple Inc.、Qualcomm Technologies, Inc.、Microsoft Corporation 及联想集团（Lenovo Group Ltd.）无任何关联。

## 许可证

本仓库所有原创源代码、构建脚本、补丁及文档均按 **BSD-2-Clause-Patent** 许可证授权（详见 [LICENSE](LICENSE)）；补丁所修改的上游 Project Mu `mu_basecore` 同样采用该许可证。
