# RISC-V Full-System Simulator (function-model)

> 在 AI-Huma 项目里，这个仓库是**架构行为的标准**：trace-model 由它提供执行“事实”，RTL 每提交一条指令都与它逐条对比；它也负责 SPEC 的 BBV / SimPoint / 检查点生成（`scripts/spec/`）。项目总览见总仓库 `README.md` 和 `docs/GUIDE.md`。

轻量、高性能的 RISC-V 全系统功能模拟器（M/S/U 三个特权级，Linux 可启动）。寄存器宽度由 `XLEN` 编译开关决定。
**main 上只维护 `rv64gc`（`XLEN=64`、`FP=1`、`RVC=1`）。** `rv32` 的整套代码、测试、Linux 镜像脚本保留在分支 `rv32-legacy`（删除前的 main）。

- RV64IMA（含 `*W`、`lwu/ld/sd`、`amo*.d`、`lr/sc.d`）+ Zba/Zbb/Zbs/Zbc/Zbkb/Zbkx（合称 "B" + `zbc`/`zbkb`/`zbkx`）+ `Zicond`（`czero.eqz`/`czero.nez`），F/D（默认 `FP=1`），`RVC=1` 开 C（注意 `Makefile` 中 `RVC` 默认仍为 `0`，`rv64gc` 构建须显式传 `RVC=1`）
- 地址翻译 Sv39；检查点格式版本 5（F/D）/ 4（`FP=0`）；Spike ISA（`exec.cpp`）按开关为 `rv64imafdcb_zbc_zbkb_zbkx_zicond`（`FP=1,RVC=1`）、`rv64imafdb_zbc_zbkb_zbkx_zicond`（`FP=1,RVC=0`）、`rv64imacb_zbc_zbkb_zbkx_zicond`（`FP=0,RVC=1`）、`rv64imab_zbc_zbkb_zbkx_zicond`（`FP=0,RVC=0`）
- Linux 5.15.170 + OpenSBI，启动到 `rv64 login:`

`include/xlen.h` 仍定义 `xlen_t`，源码里还留有 `XLEN==32` 的零星条件分支（死代码，不再测试）；默认 `XLEN=64`，物理地址空间见下文，不支持 4 GiB 以上的物理地址。

两类 Difftest：

- standalone 模式下基于 Spike 的 `--diff`（见 `docs/SPIKE_DIFFTEST.md`）
- 供主模拟器链接使用的 `librefcpu.a` 静态库接口（见 `docs/DIFFTEST.md`）

---

## 快速开始

需要 `g++`（C++20）和 `zlib` 开发库；不带 Spike 的构建不需要别的依赖（SoftFloat 用仓库内的 `lib/softfloat/softfloat.a`）。

### 1. 编译

```bash
make RVC=1 -j4              # rv64gc（推荐；Makefile 默认 XLEN=64 FP=1 RVC=0），产物 a.out
make RVC=1 no_spike -j4     # 同上，但产物叫 a.out.nospike（脚本和 linux/ 文档里用这个名字）
make FP=0 -j4               # 没有浮点的核（默认是 FP=1：F/D）
make RVC=1 librefcpu.a      # 给上层主模拟器链接的静态库（不依赖 Spike；XLEN/FP/RVC 必须与调用方一致）
make clean                  # 删除 a.out a.out.nospike librefcpu.a *.o *.d
```

注意：
- **`.o` 文件不区分 `XLEN`、`FP` 和 `RVC`**。在同一目录里切换其中任一开关之前必须 `make clean`，否则目标文件会混链（头文件依赖不会感知命令行的 `-DXLEN` / `-DFP` / `-DRVC`）。
- `make with_spike` 把 Spike 链进 `a.out`，需要 `SPIKE_SRC`（riscv-isa-sim 源码）和 `SPIKE_BUILD`（已构建好的目录），并且会和普通构建共用 `.o`。**推荐改用 `scripts/build_spike.sh`**，它在仓库外目录 `build-spike/` 构建，不污染普通构建（脚本默认 `XLEN=64 FP=1 RVC=0`，`rv64gc` 须显式传 `RVC=1`）：
  ```bash
  XLEN=64 FP=1 RVC=1 SPIKE_SRC=<riscv-isa-sim 源码> SPIKE_BUILD=<其构建目录> OUT=build-spike64 bash scripts/build_spike.sh
  ```
- 不带 Spike 的二进制收到 `--diff` 只打印 warning 并关闭 difftest。
- SoftFloat：`SPIKE=0` 时链接 `lib/softfloat/softfloat.a`（F/D 用到）；如果出现 ABI/行为不兼容，用 Berkeley SoftFloat 重新编译并替换该文件，头文件在 `lib/softfloat/include`。

### 2. 运行

镜像是一个平铺的二进制文件，加载到 DDR 起点 `0x80000000`；复位 PC 为 `0`，那里的启动 stub 跳到 `0x80000000`。

```bash
./a.out --image path/to/image.bin                # 或简写 ./a.out path/to/image.bin（只有一个参数时当作镜像）
```

standalone 的行为：
- 默认打开 UART 打印；`REF_UNBUF=1` 让输出在重定向时也实时刷新。
- 停止条件：`ebreak`（打印退出码；OpenSBI 探测用的 semihosting 序列不算）、客户机的 SBI 关机调用（`poweroff`）、非法访存、`--max-insts` / `REF_MAX_INSTS` 到达上限。`wfi` 按可退休的 NOP 处理，不会停止。
- 访存地址只允许落在 RAM 和已实现的 MMIO 白名单中，非法地址立即报错退出。

### 3. 启动 Linux

镜像由 `linux/mkimage.sh` 生成，细节见 [linux/README.md](linux/README.md)。预先构建好的 rv64gc 内核/OpenSBI/rootfs 目录位于 `~/work/AI-Huma-data/linux_rv64gc`（无 C 的旧版 `linux_rv64` 仅作对照；`rv32` 已归档至 `rv32-legacy`）。

```bash
# rv64gc（注意 linux/mkimage.sh 默认仍为 KOFF=0x400000/DTS=ttg.dts，rv64 须显式传入）
make RVC=1 no_spike -j4
KOFF=0x200000 DTS=ttg64gc.dts MEM=0x10000000 bash linux/mkimage.sh ~/work/AI-Huma-data/linux_rv64gc /tmp/linux64gc.bin
REF_UNBUF=1 ./a.out.nospike --image /tmp/linux64gc.bin       # 到 "rv64 login:"，约 1–5 秒（快速路径）
```

登录提示之后系统空转，不会自己退出；用 `REF_MAX_INSTS=<n>` 限制，到上限会打印 `Simulation Timeout`（对只想看到登录提示的运行这是正常结束方式）。

### 4. Spike 对拍

用 Spike 构建（见上）后：

```bash
REF_UNBUF=1 REF_MAX_INSTS=<n> build-spike/a.out --image <image.bin> --diff
```

rv64 的定向测试（约 33 万条指令的 ISA 测试、Sv39 测试，以及 trace-model 的 cpu-tests）一次完成：

```bash
SPIKE_SRC=... SPIKE_BUILD=... bash tests/rv64/run.sh <工作目录>     # 需要 trace-model 检出在 ../trace-model（或 TRACE=<路径>）和 RISC-V 交叉编译器
```

官方 riscv-tests 的 `rv64uf`（11 个）和 `rv64ud`（12 个）自检用例用 `tests/rv64/riscv-tests-fp.sh <工作目录>` 跑（`RISCV_TESTS` 指向带 `isa/` 的检出，默认 `~/work/simulator/baremetal/riscv-tests`）：每个既要自检通过（`a0 = 0` 后 `ebreak`），又要和 Spike 逐条一致；23 个全部通过。

同一个脚本在最后还会构建 `FP=1` 的 Spike 对拍版本，跑三个浮点测试（`FP_TESTS=0` 跳过）：`rv64-fp`（约 13 万行汇编、35 万条指令：F/D 每条指令 × 5 种舍入模式 × 特殊操作数，含 NaN-boxing、动态舍入、`fcsr` 访问、`flw/fld/fsw/fsd`）、`rv64-fp-trap`（`mstatus.FS` 为 Off 时的非法指令、保留的舍入模式/格式/编码、FS/SD 随浮点状态变化）和 `fp-kernels`（编译器生成的矩阵乘、Horner、牛顿迭代、整数和浮点互转）；每条指令之后由 Spike 逐条比对 x、f 寄存器和全部 CSR，三个全部一致。

结果：rv64 共 54 个程序，52 个一致，剩下 2 个是已知的平台差异（`software-interrupt-vectored` 的 `mip.MSIP`、`timer-interrupt-mask` 的 `mip.MTIP`：这两个中断源在平台里，Spike 里没有）。详细验证范围见 [docs/SPIKE_DIFFTEST.md](docs/SPIKE_DIFFTEST.md)。

---

## 命令行参数

| 参数 | 说明 |
| :--- | :--- |
| `--image <file>` | 要加载的平铺二进制镜像（DDR 起点）。 |
| `--flash-image <file>` | 加载到启动窗口（地址 0 起，最大 1 MiB），用于前门恢复的恢复程序（`tools/ckpt2stub.py`）。 |
| `--sdcard-image <file>` | SD 卡镜像（OCSDC 设备）。 |
| `--reset-pc <addr>` | 复位 PC，默认 0。 |
| `--mode <mode>` | `normal`（默认）、`bbv`、`ckpt`、`restore`、`special-ckpt`。 |
| `--diff` | Spike 对拍（**仅 normal 模式、仅 Spike 构建有效**，其余情况打印 warning 并关闭）。 |
| `--out-bbv <file>` | `bbv` 模式：BBV 输出文件。 |
| `--points <file>` | `ckpt` 模式：SimPoint 的 `.points` 文件；`special-ckpt` 模式：绝对指令数目标列表。 |
| `--ckpt-dir <dir>` | `ckpt` / `special-ckpt` 模式：检查点输出目录。 |
| `--restore-file <file>` | `restore` 模式：要恢复的检查点。 |
| `--restore-mem-only` | `restore` 模式：只恢复内存，CPU 和设备从复位开始（前门恢复，见 `docs/FRONTDOOR_RESTORE.md`）。 |
| `--max-insts <n>` | 最多执行 n 条指令（`restore` 模式从恢复点起算）。 |

### 环境变量

| 变量 | 作用 |
| :--- | :--- |
| `REF_UNBUF` | 输出不缓冲（重定向到文件时也能实时看到控制台）。 |
| `REF_MAX_INSTS` | 所有模式的指令数上限（默认不设上限），到达打印 `Simulation Timeout`。 |
| `REF_INTERVAL` | BBV / 检查点的区间长度，按用户态指令数计，默认 1e8；`bbv` 与 `ckpt` 必须一致。 |
| `REF_FORCE_REF_ONLY` | 非 0 时打开 `ref_only`（参考模型专用行为）。 |
| `REF_NO_FAST` | 关闭基本块快速路径，走通用循环（用于对照验证）。 |
| `REF_STATE_DIGEST`、`REF_STATE_DIGEST_BLOCK`、`REF_STATE_DIGEST_FULL`、`REF_DIGEST_LIST` | 状态摘要，用于比较快速路径与通用路径、前门与后门恢复（`tools/frontdoor_check.sh`）。 |
| `REF_PC_EVERY`、`REF_PC_RING`、`REF_TRAP_TRACE`、`REF_TRAP_EVERY`、`REF_UART_TRACE`、`REF_OCSDC_PROBE_TRACE`、`REF_INIT_PRINT_TRACE`、`REF_STOP_AT_SHELL`、`REF_FAST_STATS` | 调试开关，见 `exec.cpp`。 |

---

## 地址空间布局（rv32、rv64 相同）

当前实现采用“**256 MiB SDRAM + 2 GiB DDR + 离散 IO word 存储**”，物理地址严格白名单检查：

### RAM（两段独立分配）
- SDRAM：`0x40000000 - 0x4fffffff`（256 MiB）
- DDR：`0x80000000 - 0xffffffff`（2 GiB）
- 两段之间的空洞不是 RAM，访问触发非法访存错误

### IO / Boot（离散存储）
- `0x00000000 - 0x000fffff`：启动窗口（启动 stub、`--flash-image`；`0x1000` 附近是 Boot ROM stub）
- `0x10000000 - 0x100000ff`：UART（ns16550a）
- `0x10000004`：OpenSBI 兼容寄存器（初始化写 `0x00006000`）
- `0x1fb00000 - 0x1fb00fff`：XPS INTC
- `0x1fd0e000 - 0x1fd0e0ff`：Timer（`+0` 低位读取返回 `sim_time`，`+4` 高位返回 0，`+8` mtimecmp）
- `0x1fe10000 - 0x1fe100ff`：OCSDC

低地址和外设地址按 `word_addr -> word_data` 离散存储，读未初始化的 IO word 返回 `0`。不在 RAM 或 MMIO 白名单内的访存直接报错：
`[RefCPU] illegal store: addr=0x..., size=... (not in RAM or implemented MMIO)`

---

## Checkpoint 格式

`zlib gzip`（写模式 `wb1`，后缀 `.gz`），按顺序写入：

1. `header`（16 字节）：`magic = "Rem\0"`（`uint32`）、`format_ver`（`uint16`）、特权级（`uint16`）、`ram_size`（`uint32`，DDR 字节数）、`io_range_count`（`uint32`）
2. `sdram_size`（`uint32_t`，256 MiB；版本 2 没有这个字段）
3. `CPU_state`（POD 原样二进制，**大小随 XLEN 变**：rv32 为 236 字节，rv64 为 464 字节）
4. `interval_inst_count`（`uint64_t`）
5. DDR 原始字节流（`ram_size` 字节，当前 2 GiB）
6. SDRAM 原始字节流（256 MiB；版本 2 没有）
7. `io_ranges + io_data`（重复 `io_range_count` 次）：`base`、`size`（各 `uint32_t`），其后是 `size` 字节原始数据。顺序固定为 `BOOT -> UART -> XPS INTC -> TIMER -> OCSDC`

### 版本
- 版本 2/3：rv32（只在 `rv32-legacy` 分支支持）
- 版本 4：rv64（当前，`FP=0`）
- 版本 5：rv64 + F/D（`FP=1`）：`CPU_state` 里 `gpr` 后多 32 个 `uint64_t` 浮点寄存器（整体 720 字节），其后紧跟 `uint32_t fcsr`，再是 `interval_inst_count`；`FP=0` 的模拟器读它会报版本不支持，`tools/ckpt2stub.py` 能读，并在前门恢复程序里用 `fmv.d.x` 和 `csrw fcsr` 还原浮点状态。

两个宽度的 `CPU_state` 布局不同，所以互不兼容：rv64 的模拟器读 rv32 检查点会报 `Unsupported checkpoint version: 3`，反之亦然。

### 恢复

```bash
./a.out --image linux.bin --mode restore --restore-file path/to/ckpt.gz --max-insts 100000000
```

流程：`init()` 分配 DDR 和 SDRAM；校验 header（magic、版本、`ram_size`、`io_range_count`）；覆盖 `CPU_state` 和 `interval_inst_count`；覆盖 DDR 和 SDRAM；校验 IO 布局（base+size）并恢复 `io_data`。检查点的 `ram_size` 可以小于模拟器的（其余 RAM 清零）；内存按页比较后只写有变化的页，全零页不会被分配。

链接 `librefcpu.a` 的上层模拟器用 `refcpu_restore_checkpoint(ctx, path, mem_only, &restored)` 恢复，不要自己解析文件：返回区间长度（特殊检查点为 0），`restored` 是文件里的状态（mip / sip 为存储值，`refcpu_get_state` 给的是设备可见值）；`mem_only` 对应前门恢复（只恢复内存）。设备寄存器的存储值用 `refcpu_get_io_backing_word` 读（`refcpu_get_io_word` 是设备的实时读数）。trace-model 从 2026-11-16 起这样做（`driver/Load.cpp`）。

自行解析时：先校验 magic 和版本，按上面顺序用 `gzread`；`CPU_state` 的布局以 `include/ref.h` 为准（同编译器/ABI 假设）。`tools/ckpt2stub.py` 是一份现成的 Python 解析器（rv32 / rv64 都支持）。

---

## 核心接口

### `Ref_cpu`（`include/ref.h`、`exec.cpp`）
- `init(reset_pc, image, size)`：分配内存、加载镜像。
- `exec(config)`：主循环，按 `SimConfig` 处理运行模式、BBV、检查点和 Difftest。
- `RISCV()`：取指、译码、分发；`RV32IM()`（rv64 下是 RV64IM + Zba/Zbb/Zbs/Zbc）、`RV32A()`、`RV32CSR()`、`RVFD()`（OP-FP 和四种融合乘加；`flw/fld/fsw/fsd` 走 `RV32IM()` 的 load/store 代码，只是换了寄存器堆）分别处理整数、原子、CSR、浮点。
- 基本块快速路径（`exec.cpp`）：XLEN 通用，`--diff` 不经过它。
- `save_checkpoint() / restore_checkpoint()`（`simpoint.cpp`）：见上。

### `SpikeRef`（`include/spike_ref.h`，仅 Spike 构建）
- `step(n)`、`reg_check(state, priv)`、`sync_state(state, priv)`。

### `refcpu_api`（供主模拟器链接）
- 头文件 `include/api/refcpu_api.h`，产物 `librefcpu.a`，不依赖 Spike，不走 `main.cpp`；默认静默，`refcpu_set_uart_print(ctx, true)` 打开 UART 打印。
- `RefCpuState` 里的寄存器是 `refcpu_xlen_t`（rv32 为 32 位，rv64 为 64 位），所以链接方必须用同一个 `XLEN` 编译。

---

## 目录结构

| 路径 | 内容 |
|---|---|
| `main.cpp` | 命令行解析 |
| `exec.cpp` | 指令执行、MMU（Sv32/Sv39）、CSR、设备（UART/XPS INTC/OCSDC/Timer）、快速路径、Spike 对拍循环 |
| `simpoint.cpp` | BBV 生成、检查点保存与恢复 |
| `refcpu_api.cpp`、`include/api/refcpu_api.h` | 静态库接口 |
| `include/` | `xlen.h`（XLEN 相关类型和掩码）、`ref.h`、`CSR.h`、`RISCV.h`（地址与操作码）、`spike_ref.h` |
| `lib/` | `softfloat/`（`softfloat.a` 和头文件）、`include/`（Spike/fesvr/fdt 头文件，Spike 构建用） |
| `linux/` | 设备树、rv64 内核配置片段、`mkimage.sh`（拼 Linux 镜像） |
| `tools/` | `ckpt2stub.py`（检查点转前门恢复程序）、`frontdoor_check.sh` |
| `tests/rv64/` | rv64 对拍用的定向测试生成器和 `run.sh` |
| `scripts/` | `build_spike.sh`、`run_bbv.sh`、`run_ckpt.sh`；`scripts/spec/` 与 `scripts/wl/` 为早期 rv32imab 检查点流水线（归档参考，现行 rv64gc 535 点库位于集群共享存储） |
| `SimPoint/simpoint` | SimPoint 3.2 的 x86 Linux 二进制（Mac 上要自己编译，见 `scripts/spec/README.md`） |
| `docs/` | 下面列出的文档 |
| `build-spike/` | `scripts/build_spike.sh` 的默认输出（不进 git） |

---

## C 扩展（`RVC=1`）

`Makefile` 中 `RVC` 默认仍为 `0`；`main` 目标配置 **`rv64gc`** 须显式传入 `RVC=1`（与 F/D 同时开启）。

- 取指单位是半字：`pc` 只要求 2 字节对齐，一条 32 位指令可以从任意半字开始，第二个半字可以在下一个 cache line 或下一页（独立翻译，缺页时 `mtval` = `pc+2`）。
- 16 位指令在取指时展开成等价的 32 位指令（`include/rvc.h`，一个纯函数），后面的执行代码不变；`ilen`（2 或 4，`RefCpuStepInfo.inst_len` 给上层；`instruction` 是展开后的 32 位）用于 `pc+ilen`、`jal/jalr` 的链接值、`ecall`/`ebreak` 之后的 pc。非法或保留的 16 位编码产生非法指令异常，`mtval` 是 16 位原编码（`inst_raw`）。
- `misa.C` 置位；`jalr` 目标只清第 0 位；`mepc`/`sepc` 只清第 0 位；`medeleg` 第 0 位（取指地址未对齐）只读 0。
- 快速路径（基本块缓存）也支持压缩指令：每条指令记字节偏移和长度，压缩指令展开后按 32 位指令解码；块遇到跨页的 32 位指令、48 位编码或非法编码就停下交给 `RISCV()`。带 C 的 Linux 启动实测快速路径约 300 MIPS（15 亿条指令 4.6 s），只走 `RISCV()` 单步约 50 MIPS。快速路径与单步路径的状态摘要（`REF_STATE_DIGEST_BLOCK` / `REF_NO_FAST`，含 CSR）在 Linux 前 1 亿条指令和 58 个测试程序上逐块一致。
- 不支持：48 位及更长的指令编码（当作非法指令）、`misa` 的 C 位不可写（不能关掉）、Zc*（Zcb/Zcmp 等）。
- Spike 对拍的 ISA 串加 `c`（`rv64imafdcb_zbc_zbkb_zbkx_zicond`）；`scripts/build_spike.sh` 认 `RVC=1`。
- 测试 `tests/rv64/rvc.sh <工作目录>`（及 `tests/rv64/riscv-tests-uc.sh`）：`tests/rv64/gen_rvc.py` 生成的定向测试（全部 16 位编码里非访存、非跳转的在随机寄存器值上执行；全部访存编码，含 FS 开 / 关的浮点；`c.j` / `c.jal` / `c.beqz` / `c.bnez` 前后向多种偏移、`c.jr` / `c.jalr` 每个寄存器；32 位指令跨 cache line / 跨页；Sv39 下第二个半字缺页），trace-model 的 cpu-tests 带 C 编译，官方 `riscv-tests` 的 `rv64uc`，每条指令与 Spike 比较。cpu-tests 里有已知的 5 个不通过项：都是测试源码假定 4 字节指令（中断向量表的 4 字节槽位、`trap-precise-store` 用 `+8` 跳过 `ecall; sw`），以及不带 C 时也有的两个平台差异。
- Linux：`linux/ttg64gc.dts`（`riscv,isa = "rv64imafdc"`）；内核和 OpenSBI 带 C 编译（`CONFIG_RISCV_ISA_C=y`、`PLATFORM_RISCV_ISA=rv64imafdc_zicsr_zifencei`），用户态仍是 `rv64g`（不带 C）；镜像 `~/work/AI-Huma-data/linux_rv64gc/`。

---

## 已知限制

- 当前 `main` 默认配置为 **`rv64gc`**（`XLEN=64 FP=1 RVC=1`，`rv32` 已归档至 `rv32-legacy`）；未支持半精度（Zfh）、48 位以上编码、Zc* 压缩扩展及非对齐普通访存。
- `mstatus` 的写掩码保留了 WPRI 位 0、4 和 XS（15:16），与 Spike 略有差异，不影响正常软件。
- 物理地址限制为 32 位（4 GiB）；Sv39 翻译出 4 GiB 以上的物理地址按越界处理。
- Spike 对拍存在 2 个已知平台差异（`timer-interrupt-mask` 的 `mip.MTIP`、`software-interrupt-vectored` 的 `mip.MSIP`）；`--diff` 走单步循环，不经快速路径。
- 异步中断注入（`refcpu_take_forced_interrupt`）当前未清 `reserve_valid`，与 RTL 推测 `sc_clr` 存在分歧（登记在总仓 `docs/TODO.md` R-7）。

---

## 文档与脚本位置

- [docs/DIFFTEST.md](docs/DIFFTEST.md)：Difftest 用法（standalone 与静态库）。
- [docs/SPIKE_DIFFTEST.md](docs/SPIKE_DIFFTEST.md)：Spike 对拍构建、NFS 静态版与验证范围（rv64gc）。
- [docs/SIMPOINT_SPECINT2006.md](docs/SIMPOINT_SPECINT2006.md)：SimPoint 原理，现行流程与上游流程对照。
- [scripts/spec/README.md](scripts/spec/README.md)：早期 SPEC 检查点脚本说明（现行 rv64gc 535 点库位于集群 `$CLUSTER_DATA_DIR/spec06_rv64gc/`）。
- [docs/FRONTDOOR_RESTORE.md](docs/FRONTDOOR_RESTORE.md)：前门检查点恢复（rv64gc 格式版本 5）。
- [linux/README.md](linux/README.md)：Linux 镜像构建说明。
- `scripts/run_bbv.sh`、`scripts/run_ckpt.sh`：上游裸机镜像批量脚本（须在仓库根目录运行）。
