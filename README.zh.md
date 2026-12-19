# Phasar

[English](README.md) | **中文**

现代 **C++17** 脉冲星折叠档案（Folded Pulsar Archive）处理库与统一命令行工具链——面向 PSRCHIVE 的洁净室（Clean-Room）现代化重构，追求**代码简洁、性能高效、日志清晰、易于维护扩展，以及 Linux 与 macOS 开箱即装**。

## 核心特性

- **零转置 4D 连续内存模型**：将全部脉冲轮廓存于单块 64 字节对齐的连续 `[nsub, npol, nchan, nbin]` 张量中，与 PSRFITS `SUBINT` 磁盘序直接一致，彻底消除数十万次碎片化堆分配。
- **纯 CFITSIO API PSRFITS + 双层扩展接口**：不依赖外部 `psrheader.fits` 模板文件，完整支持 `PRIMARY`、`SUBINT`、`HISTORY`、`PSRPARAM`、`POLYCO`、`T2PREDICT` 读写，并自动无损透传未解析的 FITS 扩展表；通过 `ArchiveCodec` / `CodecRegistry` 与 `FitsHduHandler` 预留格式级与表级扩展能力。
- **高精度时刻与可逆物理状态机**：三段式 `MJD(int_day, int_sec, frac_sec)` 保留亚飞秒级测时精度；显式追踪已施加的 `applied_dm` / `applied_dm_ref_mhz`，差分消色散天然幂等，杜绝重复变换。
- **全离线依赖，零外网构建**：轻量第三方依赖（`spdlog`、`PocketFFT`、`CLI11`、`nlohmann/json`、`Catch2`、Dear ImGui + ImPlot 及 C11 重写版 [pgplot](https://github.com/astronomy-software-hub/pgplot)）均已离线内置于 [`third_party/`](third_party/README.md)，系统层面仅需安装 **CFITSIO**。
- **清晰的分模块日志系统**：底层基于 `spdlog` 私有封装（不污染公共头文件），按模块输出（`core`、`io.psrfits`、`ops`、`rfi`、`plot`、`cli`）；全部日志严格输出到 `stderr`，确保 `stdout` 管道（`--json` / 表格）绝对干净。
- **出版级与原生窗口绘图**：可选 `phasar_plot` 模块内置自研 C11 PGPLOT，一套代码直出抗锯齿 PNG、原生矢量 PDF、LaTeX、PostScript 及 `/SDL` 跨平台原生窗口；核心计算库始终零图形依赖，HPC 无头节点传 `-DPHASAR_WITH_PGPLOT=OFF` 即可关闭。
- **黄金数值验证**：自动化回归测试直接对标 PSRCHIVE `pam -DFTp`（含负带宽、色散延迟、零权重通道与 Coherence 全偏振），最大相对误差 `8.37 × 10⁻⁶`（在 0.5 个 int16 LSB 量化极限内）。

---

## 截图

| `psrpazi` — 兼容 pazi 的 PGPLOT 消干扰器 | `psrgui` — Dear ImGui + ImPlot 工作台 |
| :---: | :---: |
| ![psrpazi](docs/images/psrpazi.png) | ![psrgui](docs/images/psrgui.png) |

`psrpazi` 截图为按 `a` 累计全部子积分后的动态谱，带通道光标横线、实时频率刻度、总轮廓与顶部信息栏；`psrgui` 展示轮廓、动态谱、相位-时间与逐格 S/N 视图，以及 DM 扫描和 RFI 工具。

---

## 分层架构

严格的单向 DAG 依赖，每个子模块独立维护 `CMakeLists.txt`：

```text
[L4] phasar_cli (统一 CLI)      [L4] phasar_plot (可选 C11 PGPLOT 绘图)
         │                                     │
         ├───────────────────┬─────────────────┘
         ▼                   ▼
[L2] phasar_ops         [L2] phasar_rfi
(FFT/消色散/压缩/管线)   (掩码/中值/IQR/SumThreshold)
         │                   │
         └─────────┬─────────┘
                   ▼
          [L1] phasar_io (CodecRegistry + PsrfitsCodec + FitsHduHandler)
                   │
                   ▼
          [L0] phasar_core (MJD, Archive, ExtensionStore, Error, log)
```

完整架构设计、日志规范与扩展清单见 [docs/DESIGN.md](docs/DESIGN.md)。

---

## 构建与安装（Linux & macOS）

### 环境要求

- CMake ≥ 3.18，支持 C11 与 C++17 的编译器（GCC 9+ / Clang 10+ / Apple Clang）
- **CFITSIO**（唯一必选系统依赖）
- 可选依赖（自动探测，缺失时自动降级）：`OpenMP`（macOS 为 `libomp`）、`SDL2`、`libpng`、`FreeType`、`X11`

#### Linux（Debian / Ubuntu / Deepin）

```bash
# 最小安装（无头计算 + PDF/PS/LaTeX 矢量出图）
sudo apt install cmake g++ pkg-config libcfitsio-dev

# 可选：启用 /SDL 交互窗口、抗锯齿 /PNG 与 FreeType 轮廓文字
sudo apt install libsdl2-dev libpng-dev libfreetype-dev libx11-dev
```

#### macOS（Apple Silicon & Intel，Homebrew）

```bash
# 最小安装
brew install cmake pkg-config cfitsio

# 可选：启用 OpenMP 多线程、/SDL 窗口、/PNG 与 FreeType 轮廓文字
brew install libomp sdl2 libpng freetype
```

### 编译、测试与安装

```bash
cmake --preset release
cmake --build --preset release -j
ctest --preset release --output-on-failure

# 安装（含可重定位 CMake Config、pkg-config 与自包含 RPATH）
sudo cmake --install build/release
# 或安装到用户目录（无需配置 LD_LIBRARY_PATH / DYLD_LIBRARY_PATH）：
cmake --install build/release --prefix ~/.local
```

### 常用构建选项

| 选项 | 默认值 | 说明 |
| :--- | :--- | :--- |
| `PHASAR_WITH_PGPLOT` | `ON` | 启用内置 C11 PGPLOT 绘图模块（无头超算集群可设 `OFF`） |
| `PHASAR_WITH_OPENMP` | `ON` | 启用 OpenMP 并行（缺失时自动优雅降级单线程） |
| `PHASAR_WITH_FFTW3` | `OFF` | 切换系统 `fftw3f` 替代内置 BSD-3 PocketFFT |
| `PHASAR_USE_SYSTEM_DEPS` | `OFF` | 优先使用系统/Homebrew 依赖而非 `third_party/` |
| `PHASAR_BUILD_TESTS` | `ON` | 构建 Catch2 单元测试与黄金回归测试 |
| `PHASAR_ENABLE_SANITIZERS` | `OFF` | 启用 ASan + UBSan 内存与未定义行为检查（`cmake --preset asan`） |
| `BUILD_SHARED_LIBS` | `OFF` | 构建动态库（`.so` / `.dylib`）而非静态库 |

### 打包（DEB / RPM / TXZ）

```bash
cd build/release
cpack -G DEB   # Debian / Ubuntu / Deepin 安装包
cpack -G RPM   # Fedora / RHEL 安装包
cpack -G TXZ   # 便携压缩包
```

---

## 命令行快速上手

> 完整操作手册（中文）见 [docs/COMMANDS.zh.md](docs/COMMANDS.zh.md)，涵盖全部 25 个命令的详细选项与示例。

独立 `psr*` 可执行程序（`apps/psr*.cpp` 与 `bin/psr*` 一一对应）：

| 可执行程序 | 对标 PSRCHIVE 旧工具 | 核心功能 |
| :--- | :--- | :--- |
| `psrinspect` | `vap`, `psrstat`, `vip` | 快速查看头信息、维度与物理状态（表格 / `--json`） |
| `psrstat` | `psrstat` | 积分轮廓统计：S/N、峰值/相位、均值/RMS、离脉冲基线、流量、W10/W50/等效宽度 |
| `psrflux` | `psrflux` | 动态谱：逐（子积分，通道）轮廓对标准轮廓做互相关平移拟合与线性缩放/偏置拟合，输出带误差的 flux(t, f) |
| `psrdiff` | `psrdiff` | 逐轮廓比较两个档案：约化卡方（可选按离脉冲噪声方差加权）、RMS/最大差异、按偏振/通道分解 |
| `psrsp` | `psrsp` | 频谱功率：总流谱（流量—频率）与逐相位箱频谱斜率（每相位箱子加权线性拟合振幅—频率） |
| `psrdnu` | `psrdnu` | 频率偏移搜索：逐试验频率网格重新消色散后测积分 S/N，找出最优频率偏移（等价于细步 DM 搜索） |
| `psrreslice` | `reslice` | 按固定相位偏移旋转所有子积分（包装 ops::rotate_phase） |
| `psrsh` | `psrsh` | 命令脚本解释器：执行 `load`/`dedisperse`/`zap`/`fscrunch`/`stats`/`save` … 文本脚本，逐行处理档案 |
| `psrover` | `psrover` | 给所有轮廓加高斯噪声（模拟更嘈杂的观测） |
| `psrfix_single` | `fix_single` | 所有轮廓旋转半周期 |
| `psrcull` | `psrcull` | 按 S/N 阈值标记低质量子积分 |
| `psrzap_periodic` | `zap_periodic_spikes` | 标记周期性相位箱尖峰 |
| `psrdiffdelay` | `diffdelay` | 测量波段上下半段的差分延迟 |
| `psrpol` | `psrpol` | 逐相位箱偏振统计（L/I、|V|/I、PA、椭率角） |
| `psr4th` | `psr4th` | Stokes 四阶矩统计：PA/椭率直方图、交叉协方差 |
| `psrstability` | `psrstability` | 轮廓时间稳定性（逐子积分距平均轮廓的 RMS 偏差） |
| `psrwhite` | `psrwhite` | 用 PCA 去除主导特征轮廓，白化数据 |
| `psrmodel` | `psrmodel` | RVM 评估：将观测 PA 数据与旋转矢量模型对比 |
| `psrdm` | `pdmp` | DM 网格搜索 + 可选折叠周期偏移搜索（--period-range / --period-step） |
| `psrmtm` | `mtm` | 全偏振矩阵模板匹配测时（I 和 P=Q+iU 联合拟合，含 Q→I 耦合） |
| `psrwt` | `psrwt` | 按 S/N 阈值重新加权子积分和通道 |
| `psrpac` | `pac` | 偏振定标：从噪声二极管 CAL 数据估计接收机参数（差分相位、泄漏），用逆 Mueller 矩阵校正档案，可选通过标准源做通量定标 |
| `psredit` | `psredit` | 修改元数据与状态（`dm`/`rm`/`name`/`freq`/`bw`/`state`/`scale` 等） |
| `psrprocess` | `pam`, `psrsh` | 消色散、时/频/偏振/相位压缩（`-D -F -T -p -b`）、基线扣除、JSON 管线 |
| `psrzap` | `paz`, `psrzap` | 自动（`--median`/`--iqr`/`--sum-threshold`）与手动 RFI 屏蔽 |
| `psrsmooth` | `psrsmooth` | 轮廓平滑降噪：自适应傅里叶（sinc）砖墙滤波（高频噪声带估计噪声功率的最小均方误差截断）、高斯核或方波核，可选归一化，`-H` 输出谐波数 |
| `psrspa` | `spa` | 单脉冲分析：逐子积分脉冲流（总流量/峰值/相位窗）、巨脉冲检测（均值归一化 + 倍数阈值）与流量概率直方图 |
| `psrpca` | `psrpca` | 脉冲序列主成分分析：平均轮廓、特征轮廓、特征值/方差占比与逐子积分系数（子空间迭代 + Jacobi 对角化） |
| `psrmerge` / `psrsplit` | `psradd`, `psrsplit` | 按时间或频率维度拼接与切分档案 |
| `psrtoa` | `pat` | 傅里叶域（Taylor 1992）测时，内置纯 C++ Polyco / tempo2 切比雪夫相位预测器 |
| `psrfit` | `tempo` 拟合步骤 | 对 TOA 做加权高斯-牛顿拟合（offset / F0 / F1 / DM，支持档案或 `.tim` 输入），带 σ 裁剪与 `.par` 输出 |
| `psrpredict` | tempo `-pred` | 从 `.par` 与 JPL DE421 生成 TEMPO1 polyco（`--apply` 可写入档案 POLYCO 表）或 T2PREDICT ChebyModelSet 相位预测器。完整测时链：钟差表（`--clock-file`）、`--dut1`、闰秒 + TDB 级数、含自行/视差的 Roemer 延迟、Shapiro 延迟（`--no-shapiro`）、带 `DISPERSION_CONSTANT K/f²` 的色散项、球对称太阳风（`NE_SW`，`--no-solar-wind`）、glitch（`GLEP_/GLPH_/GLF0_/GLF0D_/GLTD_…`）、双星模型 BT/ELL1/ELL1H/DD/DDGR/T2/MSS。台址依次取档案 ANT_X/Y/Z、`--site`、`--site-xyz` |
| `psrrm` | `rmfit` | 旋转测量（RM）搜索与四偏振档案的法拉第改正 |
| `psrplot` | `pav`, `psrplot` | 出版级 PDF/PNG/LaTeX 或 `/SDL` 交互窗；图型：summary、profile、pol、freq、time、dynspec、spectrum（流量−频率）、binslope（频谱斜率−相位） |
| `psrpazi` | `pazi` | PGPLOT 键盘/光标消干扰器：f/t/b 模式、右键屏蔽、相位区间编辑、撤销、保存 |
| `psrgui` | `pazi` | Dear ImGui 工作台：热图、框选 RFI 屏蔽、DM 实时预览、相位区间删除 |

### 常用示例

```bash
# 快速仅头检查（不分配/读取轮廓样本数据）
psrinspect obs.fits
psrinspect -q --json obs.fits | jq '.shape'

# 修改 DM 与脉冲星名称
psredit obs.fits -c dm=26.764,name=J0437-4715 -o obs_fixed.fits

# 消色散 + 频压 + 时压 + 偏振压（等价于 pam -DFTp）
psrprocess obs.fits -D -F -T -p -o obs.DFTp

# 执行声明式 JSON 批处理管线
psrprocess obs.fits --pipeline recipe.json -o obs.proc.fits

# 自动 + 手动 RFI 消干扰
psrzap obs.fits --edge 0.05 --freq 1200:1220 --iqr --sum-threshold -e zap

# 按时间或频率拼接 / 拆分
psrmerge part1.fits part2.fits -o combined.fits
psrsplit combined.fits --nsub 4 -o chunk

# 脉冲到达时间测量（tempo2 格式 .tim 输出到 stdout，或用 -o 落盘）
psrtoa obs.ar -s template.ar > obs.tim
psrtoa obs.ar -s template.ar -n 64 -o obs.tim      # 只用前 64 个傅里叶谐波拟合

# 绘图（原生 SDL 窗口或出版级矢量/光栅文件）
psrplot obs.fits -D                             # 弹 /SDL 窗（2x2 总览图）
psrplot obs.fits -D --kind summary -o fig.pdf   # 原生矢量 PDF
psrplot obs.fits -D --kind pol -o pol.png       # 抗锯齿 PNG（Stokes I/L/V + PA）
psrplot obs.fits -D --kind profile -o prof.tex  # 原生 LaTeX 源码

# 精细日志控制（始终输出到 stderr；每行带 [文件:函数@行] 位置标签；
# 失败由抛点记录一次 error 日志，不重复刷屏）
psrprocess -v obs.fits -D -o out.fits
psrprocess --log-level=io.psrfits:debug,ops:info --log-file=run.log obs.fits -D -F -T -p -o out.fits
```

---

## C++17 库集成示例

```cpp
#include <phasar/core/log.hpp>
#include <phasar/io/codec.hpp>
#include <phasar/ops/dispersion.hpp>
#include <phasar/ops/scrunch.hpp>
#include <phasar/rfi/median_iqr.hpp>

int main() {
    phasar::log::init({phasar::log::Level::Info});

    phasar::Archive arch = phasar::io::load_archive("obs.fits");
    phasar::rfi::zap_iqr(arch);
    phasar::ops::dedisperse(arch);
    phasar::ops::pscrunch(arch);
    phasar::ops::fscrunch(arch, 0);
    phasar::ops::tscrunch(arch, 0);

    phasar::io::WriteOptions wopt;
    wopt.overwrite = true;
    phasar::io::save_archive(arch, "obs.DFTp", wopt);
    return 0;
}
```

**CMake 下游集成：**

```cmake
find_package(phasar REQUIRED)
target_link_libraries(my_app PRIVATE phasar::rfi phasar::ops phasar::io phasar::core)
```

**pkg-config 编译：**

```bash
g++ -std=c++17 main.cpp -o my_app $(pkg-config --cflags --libs --static phasar)
```

---

## 开发路线与进度

| 阶段 | 内容 | 状态 |
| :--- | :--- | :--- |
| **M0** | 模块化 CMake 构建、离线 `third_party/`、`phasar_core`、`spdlog` 分模块日志 | 已完成 |
| **Phase 1A** | `phasar_io`（PSRFITS + `CodecRegistry` + `FitsHduHandler` + 未知 HDU 无损透传）、`inspect` / `edit` | 已完成 |
| **Phase 1B** | `phasar_ops`（PocketFFT/FFTW3f、`rotate`、`dedisperse`、`f/t/p/bscrunch`、`baseline`、`merge`/`split`、JSON `pipeline`）、`pam` 黄金回归测试 | 已完成 |
| **Phase 1C** | `phasar_rfi`（`TimeFrequencyMask`、中值、IQR、二维 SumThreshold）、`zap` | 已完成 |
| **Phase 1.5** | 内置 C11 PGPLOT + `phasar_plot`（`summary`、`profile`、`pol`、`freq`、`time`、`dynspec`）+ `phasar plot` | 已完成 |
| **Phase 2A** | `phasar_timing`：纯 C++ `PolycoPredictor`（TEMPO1）+ `Chebyshev2DPredictor`（tempo2 ChebyModelSet）+ Taylor (1992) 傅里叶域测时 + `psrtoa`；黄金验证对标本机 `pat -A PGS` | 已完成 |
| **Phase 2B** | `phasar_pol`：PSRCHIVE 精确一致的 `Coherence ↔ Stokes` 基变换（线/圆馈源）、差分 `defaraday` 去法拉第、RM synthesis + `psrrm` | 已完成 |
| **Phase 2C（Python）** | `pybind11` 零拷贝 NumPy 绑定：`phasar.load/save`、`Archive.data()` 视图、算子与 RFI 封装；安装至 `lib/python3.X/site-packages` | 已完成 |
| **Phase 2C（定标）** | 单轴噪声管/通量定标（`psrcal`） | 已完成 |
| **Phase 3** | `phasar_gui`（Dear ImGui + ImPlot 交互工作台） | 已完成 |
| **Phase 4** | Ceres 偏振测量方程引擎、按需扩展其他格式编解码器 | 规划中 |
