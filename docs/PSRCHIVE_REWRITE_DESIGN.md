# PSRCHIVE 架构分析与现代 C++17 重构设计蓝图

> 本文档基于对 PSRCHIVE 源码仓库的深度静态与架构分析整理而成，旨在为新建一个**现代 C++17、高性能、无历史包袱、且兼容 PSRFITS 与现代脉冲星测时生态**的替代项目提供完整的设计基准、合规指南与落地路线图。

---

## 1. PSRCHIVE 现状深度剖析

### 1.1 项目体量与历史跨度

- **定位**：射电天文学界处理**折叠脉冲星数据（Folded Pulsar Archive）**的事实标准库与命令行工具链。
- **演进跨度**：始于 1998 年 7 月，累计 13,538+ 次提交，约 2,325 个源码文件，总代码量约 **34 万行**。
- **核心抽象**：将不同望远镜观测到的折叠脉冲星数据统一抽象为四维张量 `(nsubint, npol, nchan, nbin)` 与可扩展的天文元数据集合。

### 1.2 三层架构与模块分布

| 层级 | 目录 | 代码规模 | 核心职责与关键子模块 |
| :--- | :--- | ---: | :--- |
| **底层基础层** | `Util/` | ~12.2 万行 | `epsic`（~8.4k 行，偏振代数：Jones/Stokes/Mueller/Pauli/Spinor）；`meal`（~58.8k 行，偏振测量方程建模与 LM 求解器，同时承载自研智能指针/反射/回调框架）；`tempo`/`tempo2` 相位预测接口；`fft`、`stat`、`fitsutil`、`genutil`；`third`（Fortran SLALIB/GCVSPL 等） |
| **核心数据层** | `Base/` | ~6.2 万行 | `Classes`（`Archive`/`Integration`/`Profile` 核心容器与插件注册）；`Extensions`（50+ 元数据/历史扩展）；`Formats`（12 种文件格式，其中 `PSRFITS` 占 1.36 万行，其余 11 种遗留格式占 ~1.75 万行）；`Checks`；5 个基础 CLI（`vap`/`vip`/`psredit`/`psrtxt`/`psrconv`） |
| **科学算法与应用层** | `More/` | ~15.8 万行 | `General`（~3.4 万行，压缩/消色散/拼接/统计/脚本解释器 `psrsh`）；`Polarimetry`（~4.3 万行，全偏振与通量定标/RM/RVM/IRI2001 电离层模型）；`Timing`（~4.6k 行，傅里叶域与全偏振 MTM 测时）；`RFIMitigation`（~4.9k 行，中值/IQR/SumThreshold/LawnMower）；`Plotting`（~2.1 万行，PGPLOT 绘图）；`python`（SWIG 绑定）；`Applications`（~4.5 万行，55+ CLI 工具） |

### 1.3 值得继承的四大设计精华

重构时应保留并升级以下核心思想：

1. **统一的四维数据模型 + 严谨的物理状态追踪**
   - 显式追踪 `dedispersed`（是否已消色散）、`faraday_corrected`（是否已去法拉第旋转）、`poln_calibrated`（是否已偏振定标）、`State`（`Coherence`/`Stokes`/`Intensity`）、`Scale`（通量尺度）以及冷等离子体改正历史（`DispersionHistory`/`BirefringenceHistory`）和处理历史（`ProcHistory`），防止重复变换并保障科研可复现性。
2. **类型化可扩展元数据体系（Extension）**
   - 通过可插拔的 `Archive::Extension` / `Integration::Extension` 挂载望远镜接收机（`Receiver`）、后端（`Backend`）、指向（`Pointing`）、定标参数（`PolnCalibratorExtension`）等，避免污染核心类。
3. **声明式属性访问与统一脚本管线**
   - 通过 `TextInterface` 反射层让查询（`psrstat`）、编辑（`psredit`）、绘图（`psrplot`）与批处理（`psrsh`）共享一套属性路径模型。
4. **严谨的偏振测量方程物理框架**
   - 基于 Jones 矩阵与相干矩阵（Coherency Matrix）建立的全偏振定标（`pac`/`pcm`）与矩阵模板匹配测时（`mtm`）是脉冲星高精度科学的核心能力。

### 1.4 八大历史包袱（源码级诊断）

1. **反现代计算性能的碎片化内存布局**
   - `IntegrationManager` 存储 `std::vector<Reference::To<Integration>>`（`Base/Classes/Pulsar/IntegrationManager.h:135`）；
   - `Integration` 存储 `std::vector<std::vector<Reference::To<Profile>>>`（`Base/Classes/Pulsar/Integration.h:497`）；
   - 每个 `ProfileAmps` 内部单独 `new float[nbin]`（`Base/Classes/Pulsar/ProfileAmps.h:75`）。
   - **后果**：一个现代望远镜（FAST/MeerKAT）常见的 `(100 subint × 4 pol × 1024 chan × 1024 bin)` 档案会产生 **409,600 次独立堆分配**，指针追逐严重，无法批处理 FFT、无法 SIMD 向量化、无法零拷贝暴露给 NumPy 或 GPU。
2. **上帝类与跨库分裂实现**
   - `Pulsar::Archive`（`Archive.h` 750+ 行）集 I/O、元数据、时频偏振变换、星历模型、插件注册、策略工厂、匹配策略于一身。
   - 同一个类的声明位于 `Base/`，但大量成员函数实现散布在 `More/`（28 个 `Archive_*.C`、16 个 `Integration_*.C`、10 个 `Profile_*.C`），例如 `Base/Classes/Pulsar/Archive.h:652-653` 中明确注明 `Base/` 中无法调用 `set_model`，因其在 `More/` 中实现。模块边界和链接依赖高度脆弱。
3. **C++98 自造基础设施与全局可变状态**
   - 在 `Util/meal/src/util/` 中维护了全套 C++98 时代自研底座：侵入式引用计数 `Reference::Able`/`Reference::To`、`HeapTracked`、`Functor`、`Callback`、`Error`、`TextInterface`。
   - 全库存在 34 处 `static Option<T>` 及大量类静态标志（如 `ProfileAmps::no_amps`、`Profile::verbose`、`Archive::unload_class`），严重阻碍多线程并发与嵌入式库调用。
4. **Autotools 构建系统 + 多语言混杂**
   - 依赖 GNU Autotools + `PSRHOME`/`LOGIN_ARCH` 环境变量 + `packages/*.csh` 手工编译脚本；默认关闭共享库，需显式 `--enable-shared` 才能构建 Python 绑定。
   - 代码库混杂 **60+ 个 Fortran 77 文件**（`Util/third/star/` SLALIB、`Util/tempo/ephio.f`、`More/Polarimetry/iri2001/`、`Base/Formats/EPN/rwepn.f`、`Base/Formats/UVM/uvmlib/` 等），必须维护 C/C++/F77 混合工具链。
5. **深度耦合已淘汰的 PGPLOT 图形库**
   - `More/Plotting/` 及交互工具（`pazi`/`paas`/`pdmp`/`psrzap` 等）中存在 **975 处** `cpg*` 直接调用。PGPLOT 安装困难、依赖 X11 转发、且商业使用受限。
6. **12 种遗留望远镜格式 + CFITSIO 模板文件强依赖**
   - `Base/Formats/` 维护了大量早已退役望远镜后端的旧格式（Timer/WAPP/BPP/PuMa/EPOS/ASP/UVM/EPN/pdv_KtZ 等），而现代观测几乎已统一至 PSRFITS。
   - PSRFITS 写出依赖外部模板文件 `Base/Formats/PSRFITS/psrheader.fits` 并通过非线程安全的 `fits_execute_template` 解析（`Base/Formats/PSRFITS/FITSArchive.C:919`）。
7. **脆弱的 SWIG Python 绑定**
   - `More/python/psrchive.i` 采用古老的 SWIG 手工封装，API 覆盖不全、非零拷贝、不支持现代 `pip install` 生态。
8. **外部进程耦合与碎片化 CLI 生态**
   - 相位预测强耦合外部 `tempo`/`tempo2`（如 `Util/tempo/tempo++.C:148` 直接通过 shell 调用外部 `tempo` 程序读写临时文件），未原生解耦支持新一代测时库（如 PINT）。
   - 55+ 个命令行工具缩写晦涩（`pam`/`pat`/`pac`/`paz`/`pazi`/`pav`/`pdv`/`vap`/`vip`/`pcm` 等），存在明显功能重叠（如 `pav` vs `psrplot`、`vap` vs `psrstat` vs `psredit`、`psrzap` vs `pazi`），学习曲线陡峭。

---

## 2. 开源许可证与二次开发合规指南

### 2.1 主项目协议：AFL-2.1

PSRCHIVE 主仓库以及子模块 `Util/meal/`、`Util/epsic/` 均采用 **Academic Free License v2.1 (AFL-2.1)**（见根目录 `COPYING`），属于**宽松型（Permissive、非传染性）开源协议**：

- **允许**：免费复制、修改、二次开发、商业使用、再分发，**不强制衍生作品开源**；包含明确的专利许可（附带第 10 条专利诉讼终止条款）。
- **义务**：
  1. 衍生作品源码必须保留原始版权、专利、商标与许可声明，并显著标注修改声明（Attribution Notice，第 6 条）；
  2. 未经许可不得使用原作者/贡献者名称或商标宣传衍生产品（第 4 条）；
  3. 对外分发时需采取合理措施让接收方明示同意协议条款（第 9 条）；
  4. **注意**：FSF 认定 AFL-2.1 与 **GPLv2 不兼容**，不宜直接与 GPLv2 代码混合打包分发。

### 2.2 仓库内部第三方混合许可证雷区

若直接复用 PSRCHIVE 源码，**必须规避或剔除**以下非 AFL-2.1 文件与可选依赖：

| 路径 / 外部库 | 实际协议 | 合规风险与处理建议 |
| :--- | :--- | :--- |
| `Util/third/star/`（27 个 SLALIB Fortran 文件） | **GPLv2+** | **强传染性**，且与 AFL-2.1 存在兼容性冲突；必须用 **ERFA (BSD-3)** 替换 |
| `Util/third/gnu/`（`getopt.c` 等） | **LGPLv2+** | 现代系统无需自带 `getopt`，直接删除 |
| `Util/genutil/malloc16.c` | 内嵌 `fftw-3.1.2`（GPLv2+）片段 | C++17 直接使用 `std::aligned_alloc` 替代 |
| `Util/third/parsifal/` | `All Rights Reserved`（无明确开源协议） | 存在版权不明风险，直接删除 |
| 外部库 `FFTW3` / `GSL` / `PGPLOT` | `FFTW3` GPLv2+、`GSL` GPLv3、`PGPLOT` **限制商用** | 若未来需闭源或商用，改用 **PocketFFT (BSD-3)**、**Eigen (MPL-2.0)**、**Ceres (BSD-3)**，并彻底去除 PGPLOT |

### 2.3 路线合规建议

- **推荐路线（Clean-room 从零重写）**：物理公式、信号处理算法与 PSRFITS 数据格式规范本身不受著作权限制。只要**不直接复制粘贴 PSRCHIVE 源代码**，并全部选用宽松协议依赖（ERFA/CFITSIO/PocketFFT/Eigen/Ceres/CLI11），新项目可以自由选择 **MIT / Apache-2.0 / BSD-3 / 私有商业协议** 发布，彻底无历史合规隐患。
- **可选路线（裁剪复用）**：仅允许复用明确标注 AFL-2.1 的代码，遵守署名与修改声明义务，并先剔除上述全部第三方雷区目录。

*(注：以上为基于仓库文件的工程合规分析，涉及正式商业发布时建议由专业法务复核。)*

---

## 3. 现代 C++17 重构总体架构设计

### 3.1 技术栈选型（零 Fortran、零 Autotools、零 PGPLOT）

选择 **C++17** 作为基准标准：完整享有 `std::unique_ptr`/`shared_ptr`/`optional`/`variant`/`string_view`/`filesystem` 等现代特性，同时兼容几乎所有超算集群与主流 Linux 发行版（GCC 8+ / Clang 7+）。

| 能力领域 | 推荐选型 | 协议 | 选型理由 |
| :--- | :--- | :--- | :--- |
| **构建系统** | **CMake 3.18+** + `FetchContent` / `vcpkg` / `conda` | BSD-3 | 跨平台、IDE 友好、告别 Autotools 与 `PSRHOME` |
| **线性代数** | **Eigen3**（纯头文件） | MPL-2.0 | 表达式模板 + SIMD 加速，替代 `Util/epsic` 大量手写矩阵 |
| **FFT** | **PocketFFT**（默认内置）+ **FFTW3**（可选后端） | BSD-3 / GPLv2+ | PocketFFT 零依赖且商用无忧；开源/科研集群可一键启用 FFTW3 批处理加速 |
| **FITS I/O** | **CFITSIO**（纯 API 编程建表，编译期启用 reentrant） | 类 MIT/BSD | 100% 兼容 PSRFITS，彻底摒弃非线程安全模板文件 |
| **高速存储（可选）** | **HDF5**（或 Zarr/Arrow） | BSD | 面向超大文件分块并行 I/O 与现代数据流水线 |
| **天文历算** | **ERFA**（C 语言，IAU SOFA 开源实现） | BSD-3 | 彻底消灭 Fortran 编译器与 GPL SLALIB 依赖 |
| **非线性优化/偏振** | **Ceres Solver**（或 Eigen LM） | BSD-3 | **内置自动微分（Jet）**，只需编写前向物理模型即可自动算雅可比矩阵，替代 5.9 万行 `MEAL` |
| **CLI / 配置 / 日志** | **CLI11** + **nlohmann/json** + **spdlog** | BSD / MIT | 轻量现代，统一 git 风格子命令与结构化日志 |
| **Python 绑定** | **pybind11**（可选构建目标） | BSD-3 | 原生 Buffer Protocol，**零拷贝**暴露给 NumPy |
| **测试与基准** | **Catch2**（或 GoogleTest）+ **Google Benchmark** | BSL / Apache-2.0 | 单元测试 + 对标 PSRCHIVE 的黄金数值回归测试 |
| **可视化** | **核心库零图形依赖** | — | 彻底移除 PGPLOT；绘图交由 Python（matplotlib/Plotly）或独立 Web 前端 |

### 3.2 严格单向 DAG 分层目录结构

杜绝 `Base`/`More` 跨库分裂与循环依赖，采用清晰的多目标库分层：

```text
<project-name>/
├── CMakeLists.txt
├── cmake/                      # Find 模块、依赖拉取、编译器选项
├── include/<ns>/
│   ├── core/                   # [L0] 纯数据与基础类型（零重型外部依赖）
│   │   ├── mjd.hpp             #      高精度天文时刻 (int64 day + double sec)
│   │   ├── tensor_view.hpp     #      轻量多维数组视图 (类 C++23 mdspan)
│   │   ├── state.hpp           #      物理状态机 (PolState, FluxScale, DM/RM 状态)
│   │   ├── metadata.hpp        #      强类型元数据与扩展表 (Receiver/Backend/Pointing)
│   │   ├── history.hpp         #      结构化处理历史记录
│   │   ├── archive.hpp         #      核心 4D 连续内存 Archive 容器
│   │   └── predictor.hpp       #      PhasePredictor 抽象接口
│   ├── io/                     # [L1] 编解码层（仅依赖 core）
│   │   ├── codec.hpp           #      ArchiveReader / ArchiveWriter 接口与工厂
│   │   ├── psrfits_codec.hpp   #      完整 PSRFITS 读写器 (CFITSIO 纯 API)
│   │   └── hdf5_codec.hpp      #      可选现代高速格式后端
│   ├── ops/                    # [L2] 基础信号处理算子（依赖 core + FFT）
│   │   ├── fft_backend.hpp     #      批处理 1D R2C/C2R FFT 抽象 (PocketFFT / FFTW3)
│   │   ├── rotate.hpp          #      傅里叶域亚 bin 相位旋转
│   │   ├── dispersion.hpp      #      消色散 (dedisperse) 与参考频点重算
│   │   ├── scrunch.hpp         #      tscrunch / fscrunch / pscrunch / bscrunch
│   │   ├── baseline.hpp        #      基线估计与扣除、SNR/RMS 统计
│   │   ├── combine.hpp         #      时间/频率拼接 (merge) 与切分 (split)
│   │   └── pipeline.hpp        #      声明式算子管线与自动 History 记录
│   ├── rfi/                    # [L2] RFI 消干扰模块（依赖 core）
│   │   ├── mask.hpp            #      时频掩码 (TimeFrequencyMask)
│   │   ├── median_iqr.hpp      #      中值滤波与 IQR 自动通道检测
│   │   └── sum_threshold.hpp   #      SumThreshold 二维动态谱消干扰
│   ├── timing/                 # [L3] 测时与星历模块（依赖 core + ops）
│   │   ├── polyco.hpp          #      纯 C++ Polyco 解析与求值器
│   │   ├── t2predictor.hpp     #      纯 C++ Tempo2 二维切比雪夫预测求值器
│   │   ├── fourier_shift.hpp   #      Taylor (1992) 傅里叶域相位梯度拟合 (PGS/FDM)
│   │   └── toa.hpp             #      标准 Tempo2 / PINT .tim 输出
│   └── pol/                    # [L3] 偏振与定标模块（依赖 core + ops + Eigen/Ceres）
│       ├── stokes_jones.hpp    #      Coherence <-> Stokes 变换、Jones/Mueller 代数
│       ├── faraday.hpp         #      去法拉第旋转 (defaraday) 与 RM 拟合 / RM Synthesis
│       ├── calibrator.hpp      #      噪声二极管偏振定标与通量定标
│       └── measurement_eq.hpp  #      基于 Ceres 自动微分的通用偏振测量方程求解器
├── src/                        # 与 include 镜像的 .cpp 实现
├── apps/                       # [L4] 统一 CLI 入口 (单二进制 + 子命令)
├── python/                     # [L4] pybind11 零拷贝 Python 绑定
└── tests/
    ├── unit/                   # 单元测试
    ├── golden/                 # 对标 PSRCHIVE 的黄金数值一致性回归测试
    └── benchmarks/             # 性能基准测试
```

**分层铁律**：
- `L0 (core)` 仅依赖 C++17 STL，确保数据结构绝对干净、可独立编译测试；
- 禁止上层向 `Archive` 类注入成员函数，所有操作均以独立算子或编解码器形式存在；
- 禁止使用任何全局可变静态状态，全部配置以值对象显式传入，确保天然线程安全。

### 3.3 核心数据结构设计（Data-Oriented Design）

采用**连续 4D 内存块 + 轻量多维视图**，一次内存分配替代 PSRCHIVE 的几十万次堆分配：

```cpp
#pragma once
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace psrkit {

// 高精度天文时刻：绝不能用单个 double 存 MJD（double 在 MJD~60000 时仅剩微秒精度）
struct MJD {
    int64_t int_day  = 0;    // 整数儒略日
    double  frac_sec = 0.0;  // 当天秒数 [0, 86400)，更高精度可拆为 int_sec + frac_sec

    double diff_seconds(const MJD& other) const noexcept {
        return static_cast<double>(int_day - other.int_day) * 86400.0
               + (frac_sec - other.frac_sec);
    }
};

// 显式物理状态机（吸收 PSRCHIVE 最核心的物理严谨性）
struct PhysicalState {
    enum class PolState  { Coherence, Stokes, Intensity, Uncalibrated };
    enum class FluxScale { Uncalibrated, ReferenceFluxDensity, Jansky };

    PolState  pol_state         = PolState::Coherence;
    FluxScale flux_scale        = FluxScale::Uncalibrated;
    bool      dedispersed       = false;
    bool      faraday_corrected = false;
    bool      poln_calibrated   = false;
    bool      baseline_removed  = false;

    double    dm                = 0.0;  // pc cm^-3
    double    rm                = 0.0;  // rad m^-2
    double    ref_freq_mhz      = 0.0;  // 当前消色散/去法拉第参考频率
};

struct ReceiverInfo {
    std::string name;
    enum class Basis { Linear, Circular } basis = Basis::Linear;
    int    hand        = 1;     // FD_HAND: +1 or -1
    double symm_angle  = 0.0;   // FD_SANG (rad)
    double xy_phase    = 0.0;   // FD_XYPH (rad)
    double feed_angle  = 0.0;   // FA_REQ / feed angle
};

struct ObsMetadata {
    std::string source_name;
    std::string telescope;
    std::string backend;
    double ra_rad          = 0.0;
    double dec_rad         = 0.0;
    double centre_freq_mhz = 0.0;
    double bandwidth_mhz   = 0.0;  // 注意：可为负值（通道频率递减）

    std::optional<ReceiverInfo> receiver;
    std::optional<std::string>  ephemeris_par;   // 原始 .par 星历文本
    std::optional<std::string>  predictor_raw;   // 原始 POLYCO / T2PREDICT 文本
};

struct HistoryEntry {
    std::string timestamp_utc;
    std::string operator_name;
    std::string params_json;
};

// 核心 Archive：纯粹的值语义数据容器，支持移动语义、并发只读与零拷贝 NumPy 导出
class Archive {
public:
    Archive() = default;
    Archive(size_t nsub, size_t npol, size_t nchan, size_t nbin) {
        resize(nsub, npol, nchan, nbin);
    }

    void resize(size_t nsub, size_t npol, size_t nchan, size_t nbin) {
        nsub_ = nsub; npol_ = npol; nchan_ = nchan; nbin_ = nbin;
        data_.assign(nsub * npol * nchan * nbin, 0.0f);
        weights.assign(nsub * nchan, 1.0f);
        freqs_mhz.assign(nsub * nchan, 0.0);
        epochs.resize(nsub);
        durations_sec.assign(nsub, 0.0);
        folding_periods.assign(nsub, 0.0);
    }

    size_t nsub()  const noexcept { return nsub_; }
    size_t npol()  const noexcept { return npol_; }
    size_t nchan() const noexcept { return nchan_; }
    size_t nbin()  const noexcept { return nbin_; }

    // 连续存储布局：[nsub, npol, nchan, nbin]（nbin 最内层，最利于批量 FFT 与 SIMD）
    float*       raw_data() noexcept { return data_.data(); }
    const float* raw_data() const noexcept { return data_.data(); }

    float* profile_ptr(size_t isub, size_t ipol, size_t ichan) noexcept {
        return data_.data() + (((isub * npol_ + ipol) * nchan_ + ichan) * nbin_);
    }
    const float* profile_ptr(size_t isub, size_t ipol, size_t ichan) const noexcept {
        return data_.data() + (((isub * npol_ + ipol) * nchan_ + ichan) * nbin_);
    }

    float&  weight(size_t isub, size_t ichan) noexcept { return weights[isub * nchan_ + ichan]; }
    double& freq_mhz(size_t isub, size_t ichan) noexcept { return freqs_mhz[isub * nchan_ + ichan]; }

    // [nsub, nchan]
    std::vector<float>  weights;
    std::vector<double> freqs_mhz;

    // [nsub]
    std::vector<MJD>    epochs;           // bin 0 上升沿时刻
    std::vector<double> durations_sec;
    std::vector<double> folding_periods;

    ObsMetadata               meta;
    PhysicalState             state;
    std::vector<HistoryEntry> history;

private:
    size_t nsub_ = 0, npol_ = 0, nchan_ = 0, nbin_ = 0;
    std::vector<float> data_;
};

} // namespace psrkit
```

### 3.4 纯算子与可组合管线设计

所有算法保持无状态、显式传参、按子积分并行（OpenMP 或线程池），并自动追加 `HistoryEntry`：

```cpp
namespace psrkit::ops {

struct DedisperseOptions {
    std::optional<double> dm;            // 空则取 archive.state.dm
    std::optional<double> ref_freq_mhz;  // 空则取 archive.meta.centre_freq_mhz
    bool                  record_history = true;
};

void dedisperse(Archive& arch, const DedisperseOptions& opt = {});
void defaraday(Archive& arch, const DefaradayOptions& opt = {});
void fscrunch(Archive& arch, size_t factor = 0);  // 0 表示全通道合并
void tscrunch(Archive& arch, size_t factor = 0);
void pscrunch(Archive& arch);
void bscrunch(Archive& arch, size_t factor);
void remove_baseline(Archive& arch, const BaselineOptions& opt = {});

} // namespace psrkit::ops
```

### 3.5 相位预测与星历解耦

不强依赖 `tempo`/`tempo2` 外部二进制或庞大库：
- 定义统一接口 `PhasePredictor`：
  ```cpp
  struct Phase {
      int64_t turns = 0;       // 整数圈数
      double  frac  = 0.0;     // 小数相位 [0, 1)
  };

  class PhasePredictor {
  public:
      virtual ~PhasePredictor() = default;
      virtual Phase  phase(const MJD& epoch, double freq_mhz) const = 0;
      virtual double spin_freq_hz(const MJD& epoch, double freq_mhz) const = 0;
  };
  ```
- **内置纯 C++ 求值器**：
  - `PolycoPredictor`：解析与求值标准 Tempo 1D 多项式（~150 行）；
  - `Chebyshev2DPredictor`：解析与求值 Tempo2 `T2PREDICT` 二维时间-频率切比雪夫多项式（~250 行）。
- 仅在需要从 `.par` **重新生成**预测多项式时，通过可选插件适配器调用外部 `tempo2` 或 `PINT`。

### 3.6 现代统一 CLI 设计（替代 55+ 个缩写工具）

采用类似 `git`/`cargo` 的单入口子命令设计，统一选项风格与 JSON/表格输出：

| 新子命令 | 对标的 PSRCHIVE 旧工具 | 核心功能 |
| :--- | :--- | :--- |
| `<cli> inspect` | `vap`, `psrstat`, `vip` | 查看头信息、物理状态、通道权重、信噪比、统计摘要（支持 `--json`） |
| `<cli> edit` | `psredit` | 批量修改元数据、DM/RM、星历、属性字段 |
| `<cli> process` | `pam`, `psrsh` | 组合预处理（`-D` 消色散、`-F` 频压、`-T` 时压、`-p` 偏振压、基线扣除，支持 YAML/JSON 管线文件） |
| `<cli> zap` | `paz`, `psrzap` | 自动 RFI 消干扰（IQR/Median/SumThreshold）与按通道/子积分/频率区间手动屏蔽 |
| `<cli> merge` / `split` | `psradd`, `psrsplit` | 按时间或频率维度拼接与拆分档案 |
| `<cli> toa` | `pat` | 基于模板轮廓进行傅里叶域相位拟合，输出 Tempo2/PINT `.tim` 文件 |
| `<cli> cal` | `pac`, `fluxcal`, `pcm` | 噪声二极管偏振定标、通量定标、测量方程求解 |
| `<cli> rm` | `rmfit` | 法拉第旋转量（RM）拟合与 RM Synthesis |
| `<cli> convert` | `psrconv`, `psrtxt`, `pdv` | PSRFITS / HDF5 / NumPy / ASCII 格式互转 |

### 3.7 Python 一等公民（零拷贝 NumPy 接口）

通过 `pybind11` 暴露 Buffer Protocol，Python 侧可直接以 `(nsub, npol, nchan, nbin)` 的 `np.ndarray` **零拷贝**读写底层 C++ 内存：

```python
import psrkit

arch = psrkit.load("obs.ar")
data = arch.data()          # numpy.ndarray, shape=(nsub, npol, nchan, nbin), zero-copy!
psrkit.ops.dedisperse(arch)
psrkit.ops.fscrunch(arch, 0)
psrkit.save(arch, "obs.DF.ar")
```

---

## 4. 脉冲星领域 C++ 实现关键细节与避坑清单

1. **色散常数必须遵循天文行业约定**
   - 行业统一采用精确约定值：
     $$D = \frac{1}{2.41 \times 10^{-4}} \approx 4148.808\ \mathrm{MHz^2\,pc^{-1}\,cm^3\,s}$$
   - 色散延迟：$\Delta t = D \cdot \mathrm{DM} \cdot \left(f^{-2} - f_{\mathrm{ref}}^{-2}\right)$。不要自行用物理常数重推，否则结果会与 PSRCHIVE / Tempo2 / PINT 产生系统偏差。
2. **亚 bin 相位旋转必须在傅里叶域完成**
   - 对长度为 $N$ 的实序列做 R2C FFT，对第 $k$ 次谐波乘以 $e^{-i 2\pi k \Delta\phi}$（注意符号方向与 PSRCHIVE 保持一致），再做 C2R IFFT 并除以 $N$；偶数 $N$ 需妥善处理 Nyquist 频率 $k = N/2$ 的实部对称性。
3. **PSRFITS `SUBINT` 表的 `INT16` 量化与权重语义**
   - 读取公式：$\text{val} = \text{raw\_int16} \times \text{DAT\_SCL}[p, c] + \text{DAT\_OFFS}[p, c]$。
   - 写回时需对每个 `(subint, pol, chan)` 重新计算最优缩放与偏移映射到 `[-32767, 32767]`（或提供 `FLOAT32` 写入选项）。
   - `DAT_WTS[isub, ichan] == 0` 表示该通道被屏蔽（zapped），所有统计、加权平均、压缩、拟合均必须严格跳过零权重通道。
4. **负带宽与非均匀频率通道**
   - 射电接收机下变频常产生 `OBSBW < 0`（`DAT_FREQ` 从高频到低频递减），通道间距也可能不均匀。所有算法必须直接读取 `freqs_mhz(isub, ichan)`，禁止假设频率单调递增或等间隔。
5. **PSRFITS 高精度时间字段**
   - 主头记录 `STT_IMJD`（整数天）、`STT_SMJD`（整数秒）、`STT_OFFS`（小数秒），`SUBINT` 表记录 `OFFS_SUB`（子积分中心相对观测起始的秒数）。计算每个子积分的 `epoch` 与相位对齐时，必须全程使用 `MJD{int_day, frac_sec}` 避免双精度截断误差。
6. **偏振基与 Stokes 符号约定**
   - 区分 IAU 与 PSR/IEEE 约定（圆偏振 $V$ 的符号方向以及线偏振/圆偏振馈源基转换），务必在 `ReceiverInfo` 中完整保存并传递 `FD_HAND`、`FD_SANG`、`FD_XYPH` 等参数。
7. **CFITSIO 并发安全**
   - 链接启用 `--enable-reentrant` 编译的 CFITSIO；完全用 CFITSIO C API 创建 Primary HDU 和 Binary Table，绝不调用 `fits_execute_template`。

---

## 5. 分阶段迭代路线图（MVP Roadmap）

### Phase 1：核心骨架与日常预处理（覆盖 ~70% 日常工作流）
- **目标**：替代 `vap`、`psredit`、`pam`、`psradd`、`psrsplit`、`paz` 核心功能。
- **交付项**：
  1. `L0 core`：`MJD`、`Archive`、`PhysicalState`、`ObsMetadata`、`HistoryEntry`；
  2. `L1 io/psrfits`：兼容 `PRIMARY`、`SUBINT`、`HISTORY`、`PSRPARAM`、`POLYCO`、`T2PREDICT` HDU 的完整读写；
  3. `L2 ops`：批处理 FFT 引擎、`rotate`、`dedisperse`、`tscrunch`/`fscrunch`/`pscrunch`/`bscrunch`、`remove_baseline`、`merge`/`split`、`stats`；
  4. `L2 rfi`：通道中值滤波、IQR、SumThreshold；
  5. `L4 cli`：`inspect` / `edit` / `process` / `zap` / `merge` / `split`；
  6. **黄金回归测试（Golden Suite）**：选取 5~10 个不同望远镜（FAST / Parkes / MeerKAT 等）的真实 PSRFITS 文件，对比 `pam -DFTp` 等标准命令输出，验证轮廓与元数据相对误差 $< 10^{-6}$。

### Phase 2：测时 TOA、基础偏振定标与 Python 生态（覆盖 ~90% 科研需求）
- **目标**：替代 `pat`、`pac`、`rmfit` 核心功能，并打通 Python 科研工作流。
- **交付项**：
  1. `L3 timing`：内置纯 C++ `PolycoPredictor` 与 `Chebyshev2DPredictor`；实现 Taylor (1992) 傅里叶域相位拟合（PGS/FDM）及标准 `.tim` 导出；
  2. `L3 pol`：`Coherence <-> Stokes` 转换、`invint`、`defaraday`、理想馈源/单轴噪声二极管定标、通量定标、RM 搜索与 RM Synthesis；
  3. `L4 python`：`pybind11` 零拷贝 NumPy 封装与 `scikit-build-core` 打包（支持 `pip install`）。

### Phase 3：高阶测量方程引擎与大规模数据支持
- **目标**：现代化替代 `MEAL`/`pcm`/`mtm` 与大数据流处理。
- **交付项**：
  1. 基于 **Ceres Solver** 自动微分的通用偏振测量方程建模与拟合器（含全偏振矩阵模板匹配测时）；
  2. `L1 io/hdf5` 高速分块读写后端及流式子积分处理接口（面向几十 GB 级单脉冲/长时观测档案）；
  3. 独立前端可视化与交互式 RFI 标记工具（Web / Jupyter Widget，彻底替代 PGPLOT `pazi`）。

---

## 6. 项目命名备选方案

### 候选推荐

| 类别 | 名称 | 含义与特点 | 命名空间与 CLI 示例 |
| :--- | :--- | :--- | :--- |
| **专业直白** | **PSRKit**（强推） | Pulsar Toolkit，类比 `scikit`，稳妥、清晰、不易冲突 | `psrkit::Archive` / `psrkit toa` |
| **专业直白** | **PSRX**（强推） | Next-gen PSRCHIVE，极客短名，CLI 手感极佳 | `psrx::Archive` / `psrx process` |
| **专业直白** | **PSRCore** | 强调轻量现代底层引擎定位 | `psrcore::Archive` / `psrcore` |
| **专业直白** | **PSRVault** | 对标 Archive，契合数据仓语义 | `psrvault::Archive` / `psrv` |
| **天文缩写** | **PARC**（强推） | **P**ulsar **A**rchive & **R**eduction **C**ore，4 字母，谐音 Parkes | `parc::Archive` / `parc scrunch` |
| **天文缩写** | **PACT** | **P**ulsar **A**rchive, **C**alibration & **T**iming | `pact::Archive` / `pact cal` |
| **天文缩写** | **PSRARC** | PSR Archive 的直白现代继任者，检索精准度 100% | `psrarc::Archive` / `psrarc` |
| **天文意象** | **Phasar**（强推） | **Pha**se + Pul**sar**，紧扣脉冲星相位本质，论文格调高 | `phasar::Archive` / `phasar toa` |
| **天文意象** | **Pharos** | 亚历山大法罗斯灯塔（脉冲星 = 宇宙灯塔），优雅醒目 | `pharos::Archive` / `pharos` |
| **天文意象** | **PulseCube** | 突出 4D 连续张量立方体架构革新 | `pulsecube::Archive` / `pcube` |

### 命名避坑清单

- **避免与知名通用开源撞车**：不要单叫 `Pulsar`（Apache Pulsar）、`PANDA`（pandas）、`PRISM`、`Cadence`、`Vela`、`Chronos`。
- **避免与现存脉冲星软件混淆**：`psrchive`、`psrcat`、`psrdada`、`psrsalsa`、`presto`、`dspsr`、`sigproc`、`tempo`/`tempo2`、`pint`、`pypulse`、`your`、`iqrm`、`coastguard`、`scintools`、`enterprise`。
- **正式建仓前确认**：在 GitHub、PyPI、conda-forge 上检索确认目标名称未被占用。
