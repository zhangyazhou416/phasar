# Phasar 重构设计方案（现代 C++17 脉冲星折叠档案处理框架）

> **定位**：面向 PSRCHIVE 的现代 C++17 洁净室（Clean-Room）重构方案，聚焦 **代码简洁、日志清晰、易于维护扩展、Linux/macOS 开箱即装**。
> **当前 I/O 策略**：仅原生实现 **PSRFITS** 完整读写，同时在格式层与 FITS 扩展层保留清晰插件接口。
> **当前图形策略**：核心库 100% 零图形依赖；出版/批处理出图复用自研 **C11 PGPLOT**，现代高频交互窗口采用 **Dear ImGui + ImPlot（SDL2 + OpenGL3）**。

---

## 1. 核心设计原则（防复杂度膨胀红线）

PSRCHIVE 历经近 30 年演进膨胀至 34 万行，核心痛点并非算法本身，而是**碎片化对象图、跨库上帝类、全局可变状态、晦涩抽象与脆弱构建**。Phasar 确立以下 6 条工程铁律：

1. **代码简单优先（KISS）**：
   - 核心数据全部采用**普通值语义结构体 + 连续数组**，禁止深层继承树、CRTP 魔法、侵入式引用计数与手写反射系统。
   - 算子统一为**无状态自由函数**（`void dedisperse(Archive&, const DedisperseOptions&)`），不向 `Archive` 堆砌业务成员函数。
2. **只为真正会变的点留接口**：
   - 全库仅保留 **5 个显式扩展点**（文件格式 `ArchiveCodec`、元数据与 FITS 表 `Extension`/`FitsHduHandler`、相位预测 `PhasePredictor`、FFT 后端 `FftBackend`、前端视图 `plot`/`gui`），其余代码直接写直白实现。
3. **头文件与第三方依赖严格隔离**：
   - `fitsio.h`、`spdlog`、`cpgplot.h`、`imgui.h`、`pocketfft` 等全部收敛在 `.cpp` 实现文件内部，**不污染 `include/phasar/` 公共头文件**，缩短编译时间并杜绝下游传递依赖地狱。
4. **零全局可变业务状态**：
   - 禁止 `static Option<T>` / `static int verbose`；线程数、算子参数、读写选项全部通过轻量结构体显式传递，天然支持多线程并发调用。
5. **清晰的日志与错误边界**：
   - 统一通过 `phasar::log`（基于 `spdlog`）输出结构化分级日志到 `stderr`，`stdout` 永远只输出可管道消费的数据（JSON / 表格 / `.tim`）；异常统一使用 `phasar::Error`，底层抛、边界记，绝不重复刷屏。
6. **Linux / macOS 一键编译安装**：
   - 零 Fortran、零 Autotools、零 `PSRHOME` 环境变量；仅 `cfitsio` 一个必选系统依赖，其余可选能力自动探测降级，支持标准 `cmake --install`、`pkg-config`、`find_package(phasar)`、Linux `.deb/.rpm` 与 macOS Homebrew。

---

## 2. 分层架构与 CMake Target 拓扑（严格单向 DAG）

通过独立的 CMake Target 在链接期强制单向依赖，彻底杜绝 PSRCHIVE 的 `Base/`↔`More/` 跨库分裂：

```text
                      ┌─── [L4] phasar_cli    (统一 CLI: inspect/edit/process/zap/...)
                      ├─── [L4] phasar_plot   (可选: 自研 C11 PGPLOT 静态/出版/SDL 出图)
                      ├─── [L4] phasar_gui    (可选: Dear ImGui + ImPlot 现代交互工作台)
                      └─── [L4] _phasar       (可选: pybind11 零拷贝 NumPy 扩展)
                                     │
                 ┌───────────────────┴───────────────────┐
                 ▼                                       ▼
       [L3] phasar_timing                      [L3] phasar_pol
     (Polyco/T2Predict/TOA)                 (Stokes/RM/Cal/Ceres)
                 │                                       │
                 └──────────────┬────────────────────────┘
                                ▼
       [L2] phasar_ops (FFT/OpenMP)       [L2] phasar_rfi (Mask/IQR/SumThreshold)
                 │                                       │
                 └──────────────┬────────────────────────┘
                                ▼
                 [L1] phasar_io (CodecRegistry + PsrfitsCodec + CFITSIO)
                                │
                                ▼
                 [L0] phasar_core (仅 C++17 STL + 内部 spdlog 封装)
```

| 层级 | CMake Target | 公开头依赖 | 内部私有依赖 | 职责边界 |
| :--- | :--- | :--- | :--- | :--- |
| **L0** | `phasar_core` | 仅 C++17 STL | `spdlog`（私有编译期封装） | `MJD`、`Archive`、`TensorView`、`State`、`Metadata`、`ExtensionStore`、`Error`、`log`、`PhasePredictor` 接口 |
| **L1** | `phasar_io` | `phasar_core` | `CFITSIO` | `ArchiveCodec`、`CodecRegistry`、`FitsHduHandler`、`PsrfitsCodec` |
| **L2** | `phasar_ops` | `phasar_core` | `PocketFFT`（内置）/ `FFTW3f`（可选）、OpenMP（可选） | 批处理 FFT、`rotate`、`dedisperse`、`scrunch`、`baseline`、`merge`/`split`、`pipeline` |
| **L2** | `phasar_rfi` | `phasar_core` | OpenMP（可选） | `TimeFrequencyMask`、中值/IQR、`SumThreshold`、手动区间屏蔽 |
| **L3** | `phasar_timing` | `phasar_core`, `phasar_ops` | 无（纯 C++） | `PolycoPredictor`、`Chebyshev2DPredictor`、Taylor (1992) PGS/FDM、`.tim` 导出 |
| **L3** | `phasar_pol` | `phasar_core`, `phasar_ops` | `Eigen3`、`ERFA`、Phase 3 可选 `Ceres` | `Coherence↔Stokes`、`defaraday`、RM 拟合、噪声管/通量定标、测量方程 |
| **L4** | `phasar_cli` | L0–L3 | `CLI11`、`nlohmann/json` | 单入口二进制 `phasar` 及所有子命令 |
| **L4** | `phasar_plot` | `phasar_core` | 自研 `C11 PGPLOT`（可选） | 出版级 `/PDF`、`/LATEX`、抗锯齿 `/PNG`、`/SDL` 快速预览 |
| **L4** | `phasar_gui` | L0–L2 | `Dear ImGui`、`ImPlot`、`SDL2`、`OpenGL`（可选） | 60fps 现代交互式 RFI 清理、轮廓拟合与 DM/P0 实时调参窗口 |
| **L4** | `_phasar` | L0–L3 | `pybind11`（可选） | Buffer Protocol 零拷贝 NumPy 绑定 |

---

## 3. 简洁扁平的目录结构

```text
phasar/
├── CMakeLists.txt                  # 根构建入口、选项开关、install/CPack 配置
├── CMakePresets.json               # Linux / macOS 开箱即用的 debug/release/ci 预设
├── VERSION                         # 单一版本号真相 (e.g. 0.1.0)
├── cmake/
│   ├── CompilerOptions.cmake       # 警告级别、Sanitizer、RPATH、LTO、macOS libomp 探测
│   ├── Dependencies.cmake          # system 优先 + FetchContent 自动兜底
│   ├── phasarConfig.cmake.in       # find_package(phasar) 配置模板
│   └── phasar.pc.in                # pkg-config 模板
├── third_party/
│   └── pocketfft/                  # 内置单头文件 BSD-3 PocketFFT（零外网下载）
├── packaging/
│   └── homebrew/phasar.rb          # macOS Homebrew Formula
├── include/phasar/
│   ├── core/
│   │   ├── log.hpp                 # 清晰的分模块日志门面（隐藏 spdlog 细节）
│   │   ├── error.hpp               # ErrorCode + Error 异常类
│   │   ├── mjd.hpp                 # 三段式高精度天文时刻
│   │   ├── aligned_buffer.hpp      # 64B 对齐连续内存缓冲
│   │   ├── tensor_view.hpp         # 轻量 4D/3D/1D 视图
│   │   ├── state.hpp               # 物理状态机（含差分 DM/RM 记录）
│   │   ├── metadata.hpp            # 观测元数据、ReceiverInfo、BackendInfo、SubintPointing
│   │   ├── history.hpp             # 结构化处理历史
│   │   ├── extension.hpp           # Extension 基类与值语义 ExtensionStore
│   │   ├── predictor.hpp           # Phase / PhasePredictor 抽象接口
│   │   └── archive.hpp             # 核心 4D 连续内存容器
│   ├── io/
│   │   ├── codec.hpp               # ArchiveCodec / CodecRegistry / ReadOptions / WriteOptions
│   │   ├── fits_hdu_handler.hpp    # FitsHduHandler 接口 + RawFitsHduExtension 透传
│   │   └── psrfits_codec.hpp       # PsrfitsCodec 声明（不暴露 fitsio.h）
│   ├── ops/
│   │   ├── fft.hpp                 # R2C/C2R 批处理 FFT 抽象
│   │   ├── rotate.hpp              # 傅里叶域亚 bin 相位旋转
│   │   ├── dispersion.hpp          # 差分消色散 / 参考频点更新
│   │   ├── scrunch.hpp             # tscrunch / fscrunch / pscrunch / bscrunch
│   │   ├── baseline.hpp            # 基线扣除、Off-pulse、SNR/RMS 统计
│   │   ├── combine.hpp             # merge / split
│   │   └── pipeline.hpp            # 声明式批处理管线
│   ├── rfi/
│   │   ├── mask.hpp                # 时频掩码操作
│   │   ├── median_iqr.hpp          # 中值滤波 / IQR 坏道检测
│   │   └── sum_threshold.hpp       # SumThreshold 二维消干扰
│   ├── timing/                     # [Phase 2] polyco / t2predictor / fourier_shift / toa
│   ├── pol/                        # [Phase 2-3] stokes_jones / faraday / calibrator / measurement_eq
│   └── plot/                       # [Phase 1.5] 可选绘图接口（不暴露 cpgplot.h）
├── src/                            # 与 include/phasar/ 一一镜像的 .cpp 实现
├── apps/
│   ├── phasar_cli/                 # 单一 CLI 入口 + 子命令文件（每个子命令一个 .cpp）
│   └── phasar_gui/                 # [Phase 2+] 可选 Dear ImGui + ImPlot 交互工作台
├── python/                         # [Phase 2] pybind11 绑定 + pyproject.toml
├── docs/
│   └── DESIGN.md                   # 本文档
└── tests/
    ├── unit/                       # Catch2 单元测试
    ├── golden/                     # 对标本机 PSRCHIVE (pam/vap/pat/pac) 的自动化数值回归
    └── benchmarks/                 # 性能与内存分配基准
```

---

## 4. 核心数据模型设计（L0 `phasar_core`）

### 4.1 三段式高精度 `MJD`（杜绝双精度截断）
直接对应 PSRFITS 主头 `STT_IMJD` / `STT_SMJD` / `STT_OFFS`，`frac_sec` 始终归一化在 `[0.0, 1.0)`，分辨率保持 **~0.1 飞秒**（满足脉冲星测时阵列 PTA 纳秒级测时需求）：

```cpp
namespace phasar {

struct MJD {
    int64_t int_day  = 0;    // 整数儒略日 (STT_IMJD)
    int32_t int_sec  = 0;    // 当天整数秒 [0, 86400) (STT_SMJD)
    double  frac_sec = 0.0;  // 秒内小数 [0.0, 1.0) (STT_OFFS)

    void normalize() noexcept;
    double diff_seconds(const MJD& other) const noexcept;
    MJD    add_seconds(double dt) const noexcept;
    double to_double_days() const noexcept; // 仅用于显示/粗略计算
};

} // namespace phasar
```

### 4.2 连续 4D 内存 `Archive`（与 PSRFITS 磁盘布局零转置对齐）
核验 PSRFITS `SUBINT` 规范确认：每行 `DATA` 的 Fortran 维度 `TDIM = (NBIN, NCHAN, NPOL)` 在 C 行主序下正是 `[npol, nchan, nbin]`，多行叠加即 **`[nsub, npol, nchan, nbin]`**。

- **一次 64 字节对齐分配**替代原 PSRCHIVE 几十万次 `new float[nbin]`；
- 磁盘到内存**零转置**、SIMD/FFT 批处理连续访存、Python 零拷贝共享内存；
- 子积分级附加指向与辅助色散量以轻量 SoA（`SubintPointing`）按需保存，不污染热路径数据数组。

```cpp
namespace phasar {

struct PhysicalState {
    enum class PolState  { Coherence, Stokes, Intensity, Uncalibrated };
    enum class FluxScale { Uncalibrated, ReferenceFluxDensity, Jansky };

    PolState  pol_state         = PolState::Coherence;
    FluxScale flux_scale        = FluxScale::Uncalibrated;
    bool      dedispersed       = false;
    bool      faraday_corrected = false;
    bool      poln_calibrated   = false;
    bool      baseline_removed  = false;

    double dm                     = 0.0;  // 目标/名义 DM (pc cm^-3)
    double rm                     = 0.0;  // 目标/名义 RM (rad m^-2)
    double applied_dm             = 0.0;  // 当前轮廓实际已施加的 DM
    double applied_dm_ref_mhz     = 0.0;  // 已施加消色散的参考频率
    double applied_rm             = 0.0;  // 当前轮廓实际已施加的 RM
    double applied_rm_ref_mhz     = 0.0;  // 已施加去法拉第的参考频率
};

struct ReceiverInfo {
    std::string name;
    enum class Basis { Linear, Circular } basis = Basis::Linear;
    int    hand       = 1;     // FD_HAND (+1 / -1)
    double symm_angle = 0.0;   // FD_SANG (rad)
    double xy_phase   = 0.0;   // FD_XYPH (rad)
    double feed_angle = 0.0;   // FA_REQ (rad)
    std::string tracking_mode; // FD_MODE (FA/CPA/SPA/TPA)
};

struct BackendInfo {
    std::string name;
    std::string config_file;
    int    phase = 0;          // BE_PHASE (0/+1/-1)
    int    dcc   = 0;          // BE_DCC (0/1)
    double delay = 0.0;        // BE_DELAY (s)
};

// 可选子积分级指向/辅助参数（SoA 布局，全部按 nsub 对齐）
struct SubintPointing {
    std::vector<double> lst_sec, ra_deg, dec_deg, glon_deg, glat_deg;
    std::vector<float>  fd_ang_deg, pos_ang_deg, par_ang_deg, tel_az_deg, tel_zen_deg;
    std::vector<double> aux_dm, aux_rm;
};

struct ObsMetadata {
    std::string source_name;
    std::string telescope;
    std::string observer;
    std::string project_id;
    std::string obs_mode = "PSR";  // PSR / CAL
    std::string epochs_convention = "STT_MJD"; // STT_MJD / MIDTIME / VALID

    MJD    start_epoch;
    double ra_rad          = 0.0;
    double dec_rad         = 0.0;
    double centre_freq_mhz = 0.0;
    double bandwidth_mhz   = 0.0;  // 允许负值 (OBSBW < 0)

    std::optional<ReceiverInfo>   receiver;
    std::optional<BackendInfo>    backend;
    std::optional<SubintPointing> pointing;
    std::optional<std::string>    ephemeris_par;   // PSRPARAM 原始文本
    std::optional<std::string>    predictor_raw;   // POLYCO / T2PREDICT 原始文本
};

struct HistoryEntry {
    std::string timestamp_utc;
    std::string command;
    std::string params_json;
};

class Archive {
public:
    Archive() = default;
    Archive(size_t nsub, size_t npol, size_t nchan, size_t nbin);

    void resize(size_t nsub, size_t npol, size_t nchan, size_t nbin);

    size_t nsub()  const noexcept { return nsub_; }
    size_t npol()  const noexcept { return npol_; }
    size_t nchan() const noexcept { return nchan_; }
    size_t nbin()  const noexcept { return nbin_; }

    float*       raw_data() noexcept { return data_.data(); }
    const float* raw_data() const noexcept { return data_.data(); }
    float*       profile_ptr(size_t isub, size_t ipol, size_t ichan) noexcept;
    const float* profile_ptr(size_t isub, size_t ipol, size_t ichan) const noexcept;

    float&  weight(size_t isub, size_t ichan) noexcept;
    double& freq_mhz(size_t isub, size_t ichan) noexcept;

    std::vector<float>        weights;          // [nsub, nchan]
    std::vector<double>       freqs_mhz;        // [nsub, nchan]
    std::vector<MJD>          epochs;           // [nsub]
    std::vector<double>       durations_sec;    // [nsub]
    std::vector<double>       folding_periods;  // [nsub]

    ObsMetadata               meta;
    PhysicalState             state;
    std::vector<HistoryEntry> history;
    ExtensionStore            extensions;       // 类型安全、可深拷贝的扩展槽

private:
    size_t nsub_ = 0, npol_ = 0, nchan_ = 0, nbin_ = 0;
    AlignedBuffer<float, 64> data_;
};

} // namespace phasar
```

### 4.3 统一错误处理
杜绝 C 风格错误码混杂无上下文异常，全库统一一个轻量异常类型：
```cpp
namespace phasar {

enum class ErrorCode {
    InvalidArgument,
    OutOfRange,
    FileNotFound,
    UnsupportedFormat,
    IoError,
    FitsError,
    InvalidState,      // e.g. 偏振态不支持当前操作
    NumericalError,
    NotImplemented
};

class Error : public std::runtime_error {
public:
    Error(ErrorCode code, std::string message);
    ErrorCode code() const noexcept { return code_; }
private:
    ErrorCode code_;
};

} // namespace phasar
```

---

## 5. 日志系统设计（`phasar::log`，基于 `spdlog`）

目标是让日志**既像现代服务一样清晰好排查，又不污染库调用方和命令行管道，且热路径零性能损耗**。

### 5.1 架构与头文件隔离
- **公共头文件 `include/phasar/core/log.hpp` 不直接暴露 `spdlog` 类型**（避免把 `spdlog`/`fmt` 强加给下游 C++ 用户，同时保持编译极快），或仅在 `.cpp` 内部直接调用 `spdlog`。
- **内部基于 `spdlog`（采用 `fmt` 风格 `{}` 格式化）**，按模块注册独立命名 Logger：

| 模块 Logger 名称 | 归属层 | 典型输出内容 |
| :--- | :--- | :--- |
| `core` | L0 | 状态机变更、Archive 尺寸/校验警告 |
| `io.psrfits` | L1 | 打开/写入路径、HDU 清单、字段缺失回退、读写耗时、透传未知 HDU 列表 |
| `ops` | L2 | 算子名称、关键参数（DM/参考频率/压缩因子/线程数）、执行耗时（ms） |
| `rfi` | L2 | RFI 检测算法、被屏蔽通道/子积分数量及占比（%） |
| `timing` | L3 | 相位预测器类型、有效时间跨度、TOA 拟合收敛与残差 |
| `pol` | L3 | 偏振基转换、定标源匹配、RM 拟合结果与卡方 |
| `plot` / `gui` | L4 | 绘图设备打开/渲染耗时、GUI 帧率与交互操作 |
| `cli` | L4 | 命令行解析、批处理管线步骤进度与总耗时 |

### 5.2 日志格式与输出流铁律
- **所有日志严格输出至 `stderr`**（`stderr_color_sink_mt`），**绝不写 `stdout`**——确保 `psrinspect --json obs.fits | jq`、`psrtoa ... > obs.tim` 等管道命令 100% 干净。
- 默认格式（**级别与模块按自然宽度输出，不定长填充**；终端自动彩色，重定向自动去色），每行携带 **`[源文件:函数@行]` 位置标签**（对齐 Uranus 日志规范），任何级别都能直接定位到调用点：
  ```text
  [2026-12-12 14:05:21.318] [info] [io.psrfits] [psrfits_codec.cpp:read@844] Loaded obs.ar: shape=(64, 4, 1024, 1024) freq=1250.0MHz bw=-500.0MHz (42.3 ms)
  [2026-12-12 14:05:21.335] [info] [ops] [dispersion.cpp:dedisperse@118] dedisperse: dm=26.764 ref=1250.0MHz backend=pocketfft (16.8 ms)
  [2026-12-12 14:05:21.336] [warn] [rfi] [median_iqr.cpp:detect_iqr@137] 18/1024 cells flagged by IQR (threshold=3.0)
  [2026-12-12 14:05:21.340] [error] [error] [codec.cpp:find_reader@44] No registered codec can read file: obs.bad
  ```
- **统一"记一次、抛一次"失败原语 `PHASAR_THROW(code, fmt, ...)`**：以 error 级别记录带位置标签的同一条消息后抛出携带相同消息的 `phasar::Error`——全库 98 处失败点一律走该宏；CLI 顶层捕获 `phasar::Error` 后**不再重复记录**，直接以非零码退出。可恢复场景用 `PHASAR_LOG_WARN`，不抛异常。
- **统一日志分级契约**（`trace / debug / info / warn / error / critical / off`，CLI 用 `--log-level` 或 `-q/-v/-vv` 控制，支持按模块覆盖如 `io.psrfits:debug,ops:warn`）：
  - `off`：静默（脚本/压测）
  - `error`：操作失败终止（由 `PHASAR_THROW` 在抛点自动记录，带位置）
  - `warn`：可恢复异常（缺少可选关键字、跳过零权重通道、负带宽自动适配、未知 HDU 透传、预测器窗口外取最近段）
  - `info`（CLI 默认）：每个文件 I/O 与算子的**单行摘要 + 关键参数 + 耗时**
  - `debug`（`-v`）：每个 FITS HDU/列解析细节、预测器选择与段选择、FDM 拟合质量（shift/scale/chisq）、分组布局、编解码器选择
  - `trace`（`-vv`）：逐子积分/逐通道细粒度追踪；`should_log()` 先于格式化执行，禁用语句近零开销

### 5.3 库与 CLI 配置方式
```cpp
namespace phasar::log {

enum class Level { Trace, Debug, Info, Warn, Error, Critical, Off };

struct Config {
    Level       default_level = Level::Warn; // 库默认安静，不打扰宿主；CLI 初始化为 Info
    bool        color         = true;
    std::string log_file;                    // 非空时额外写 rotating file sink
    std::string pattern       = "[%Y-%m-%d %H:%M:%S.%e] [%^%l%$] [%n] %v";
};

void init(const Config& cfg = {});           // 幂等、线程安全
void set_level(Level level);
void set_module_level(std::string_view module, Level level); // e.g. 仅开启 io.psrfits 的 debug

} // namespace phasar::log
```
CLI 统一提供全局开关（支持环境变量 `PHASAR_LOG_LEVEL` 兜底）：
- `-q` / `--quiet` → `error`
- 默认 → `info`
- `-v` → `debug`；`-vv` → `trace`
- `--log-level=io.psrfits:debug,ops:info` → 按模块精准调试
- `--log-file=run.log` → 同时落盘留痕

---

## 6. I/O 层设计：当前只做 PSRFITS + 保留双扩展口（L1 `phasar_io`）

### 6.1 仅实现 `PsrfitsCodec` 的核心要点
- **纯 CFITSIO C API**：彻底摒弃外部 `psrheader.fits` 模板与非线程安全的 `fits_execute_template`。
- **RAII 句柄封装**：内部用 `FitsFile` RAII 类管理 `fitsfile*` 生命周期与 `status` 检查，任何错误自动关闭文件并转成 `phasar::Error(ErrorCode::FitsError, ...)`。
- **Phase 1 内置支持 HDU**：`PRIMARY`、`SUBINT`、`HISTORY`、`PSRPARAM`、`POLYCO`、`T2PREDICT`。
- **关键物理/格式细节**：
  - 严格实现 `EPOCHS` 三语义（`STT_MJD` / `MIDTIME` / `VALID`）；
  - `DAT_SCL`/`DAT_OFFS` 索引 `ipol * nchan + ichan`；`INT16` 写入范围 `[-32767, 32766]` + `std::lround`，可选 `FLOAT32`；
  - 正确处理 `OBSBW < 0`（通道频率递减）与 `DAT_WTS == 0` 屏蔽通道；
  - `ReadOptions::load_data = false` 时跳过 `DATA` 列读取，实现毫秒级 `phasar inspect`。

### 6.2 两个轻量扩展接口（未来扩展零侵入）
1. **格式扩展口 `ArchiveCodec` + `CodecRegistry`**：
   - `ArchiveCodec` 仅 4 个方法：`format_name()`、`can_read(path)`、`read(path, opt)`、`write(arch, path, opt)`。
   - `CodecRegistry::create_default()` 当前**只注册 `PsrfitsCodec`**；未来接入 HDF5/Zarr 只需 `registry.register_codec(...)`，不改动任何上层代码。
2. **PSRFITS HDU 扩展口 `FitsHduHandler` + 未知表透传**：
   - `FitsHduHandler` 仅 4 个方法：`extname()`、`read(fits_ctx, arch)`、`can_write(arch)`、`write(fits_ctx, arch)`（通过内部 `FitsHandle` 传递，公开头不泄露 `fitsio.h`）。
   - 读取时遇到未注册的扩展 HDU（如 `BANDPASS`、`DIG_STAT`、`COHDDISP`、`FEEDPAR`、`FLUX_CAL`），在 `preserve_unknown_hdus = true` 时自动封装到 `RawFitsHduExtension`（保存 HDU 原始头与二进制块），写回时原样还原，确保**往返编辑绝不丢失附加扩展**。

---

## 7. 算法层、可视化与交互窗口架构（L2–L4）

### 7.1 核心算子（L2 `phasar_ops` & `phasar_rfi`）
- **统一极简风格**：所有算子是纯自由函数 + 可选 `Options` 结构体 + `ExecutionContext{num_threads}`；完成后统一通过 `ops` logger 输出单行耗时，并追加 `HistoryEntry`。
- **批处理 FFT**：内置单头文件 BSD-3 `PocketFFT` 作为默认实现（零外网依赖、无 GPL 约束）；通过 `-DPHASAR_USE_FFTW3=ON` 可选切换 FFTW3f。OpenMP 线程各自持有 `FftWorkspace`，**循环内零堆分配**。
- **差分消色散**：依据 `state.applied_dm` 与目标 DM 差值旋转，使用行业精确色散常数 $D = 1 / (2.41 \times 10^{-4})\ \mathrm{MHz^2\,pc^{-1}\,cm^3\,s}$，支持幂等重算。
- **加权压缩**：`fscrunch` / `tscrunch` / `pscrunch` / `bscrunch` 严格跳过 `weight <= 0` 通道，更新加权中心频率与子积分中点 `epoch`。
- **RFI**：`TimeFrequencyMask`、中值滤波、IQR 坏道检测、二维 `SumThreshold`、按频率/通道/子积分手动置零。

### 7.2 测时与偏振（L3 `phasar_timing` & `phasar_pol`，Phase 2–3）
- **测时**：内置纯 C++ `PolycoPredictor` 与 `Chebyshev2DPredictor`（解析 `T2PREDICT`），完全脱离外部 `tempo`/`tempo2`；实现 Taylor (1992) PGS/FDM 傅里叶相位拟合输出标准 `.tim`。
- **偏振**：基于 `Eigen3` + `ERFA` 实现 `Coherence ↔ Stokes`（区分 IAU / PSR-IEEE 约定）、`defaraday`、RM 拟合 / RM Synthesis、噪声管与通量定标；Phase 3 引入 `Ceres Solver` 自动微分替代原版 5.9 万行 `MEAL`。

### 7.3 绘图与窗口双后端（L4 `phasar_plot` & `phasar_gui`）
核心库 L0–L3 **严禁包含任何图形代码**，L4 按职责解耦为两个独立可选模块：

1. **`phasar_plot`（`-DPHASAR_WITH_PGPLOT=ON`，复用您的 C11 PGPLOT）**
   - 负责 **批处理/出版级出图 & 轻量终端弹窗**（替代 `pav` / `psrplot`）：一份代码同时输出矢量 `/PDF`、`/LATEX`、抗锯齿 `/PNG` 以及 `/SDL` 原生窗口。
   - 所有 `cpg*` 调用隔离在单一 `src/plot/pgplot_canvas.cpp` 适配器中，绝不向外扩散。
2. **`phasar_gui`（`-DPHASAR_WITH_GUI=ON`，Dear ImGui + ImPlot + SDL2 + OpenGL3）**
   - 负责 **现代高频交互式桌面工作台**（替代 `pazi` / `paas` / `pdmp`）：
     - 复用系统 `SDL2 + OpenGL3`（与自研 C11 PGPLOT 底层依赖一致），ImGui + ImPlot 均 MIT 协议、纯 C++ 编译；
     - 直接读取 `Archive::raw_data()` 60fps 渲染 2D 动态谱热图与 1D 轮廓/偏振曲线，支持鼠标滚轮缩放平移、刷选/框选 RFI、无限撤销栈、滑块实时重算 DM/RM、拖拽高斯分量拟合模板，并一键导出可复现的 `phasar zap` / `phasar process` 命令。

### 7.4 统一 CLI（L4 `phasar_cli`）
一个二进制 `phasar` + 直观子命令，替代原版 55+ 缩写工具：

| 子命令 | 替代旧工具 | 职责 |
| :--- | :--- | :--- |
| `phasar inspect` | `vap`, `psrstat`, `vip` | 查看头信息/状态/统计摘要（支持 `-c` 列选择与 `--json`） |
| `phasar edit` | `psredit` | 批量修改元数据、DM/RM、坐标、星历 |
| `phasar process` | `pam`, `psrsh` | 组合预处理（`-D -F -T -p` 及 `--pipeline recipe.json`） |
| `phasar zap` | `paz`, `psrzap` | 自动（IQR/Median/SumThreshold）与手动 RFI 屏蔽 |
| `phasar merge` / `split` | `psradd`, `psrsplit` | 按时间/频率拼接与切分 |
| `phasar plot` | `pav`, `psrplot` | （启用 PGPLOT 时）输出 `/SDL` 窗、`/PNG`、`/PDF`、`/LATEX` |
| `phasar gui` | `pazi`, `paas`, `pdmp` | （启用 GUI 时）启动 ImGui+ImPlot 交互工作台 |
| `phasar toa` / `cal` / `rm` | `pat`, `pac`, `rmfit` | [Phase 2] 测时、偏振/通量定标、法拉第 RM 拟合 |

---

## 8. 维护与扩展清单（How to Extend in 3 Steps）

为保证项目未来 5 年内仍清晰好改，所有扩展严格遵循固定模式：

| 扩展需求 | 需改动的唯一位置 | 步骤 |
| :--- | :--- | :--- |
| **新增文件格式**（如 HDF5） | `include/phasar/io/` + `src/io/` | 1. 继承 `ArchiveCodec` 实现 `can_read`/`read`/`write`；2. 在 `CodecRegistry` 注册；3. 补一个往返单测 |
| **新增 PSRFITS 扩展表**（如 `FEEDPAR`） | `include/phasar/core/` + `src/io/hdu/` | 1. 定义普通值结构体继承 `Extension`；2. 实现 `FitsHduHandler`；3. 在 `PsrfitsCodec` 构造函数注册 |
| **新增信号处理算子** | `include/phasar/ops/` + `src/ops/` | 1. 写 `Options` 结构体与自由函数；2. 记 `ops` 日志 + 追加 `HistoryEntry`；3. 注册到 `pipeline` 与 CLI |
| **新增相位预测器**（如 PINT 插件） | `include/phasar/timing/` + `src/timing/` | 1. 继承 `PhasePredictor` 实现 `phase()` 与 `spin_freq_hz()`；2. 注入到 `tscrunch`/`toa` |
| **新增绘图或交互视图** | `src/plot/` 或 `apps/phasar_gui/` | 仅只读消费 `const Archive&`，严禁反向修改 `L0–L3` |

**代码可维护性约束**：
- 单文件控制在 ~300–500 行内，每个 CLI 子命令单独一个 `.cpp`；
- 统一 `.clang-format` 风格 + `-Wall -Wextra -Wpedantic` + CI 开启 ASan/UBSan；
- 任何新算子必须配套 Catch2 单元测试（含零权重通道、负带宽 `OBSBW < 0`、单通道/单子积分边界用例）。

---

## 9. Linux 与 macOS 跨平台构建、安装与分发方案

目标：**不论 Linux（Ubuntu/Debian/Deepin/Fedora/HPC 集群）还是 macOS（Apple Silicon arm64 / Intel x86_64），3 条命令以内完成依赖安装与编译安装，零环境变量配置。**

### 9.1 依赖分级（把安装门槛降到最低）

| 依赖 | 级别 | Linux (`apt` / `dnf`) | macOS (`brew`) | CMake 策略 |
| :--- | :--- | :--- | :--- | :--- |
| **CFITSIO** | **必选（唯一）** | `libcfitsio-dev` / `cfitsio-devel` | `cfitsio` | `pkg-config` + `find_library` 自动探测 Homebrew/系统路径 |
| **spdlog / CLI11 / nlohmann_json / PocketFFT / Catch2** | **内置离线（`third_party/`）** | 无需安装 | 无需安装 | 默认使用 `third_party/` 离线源码零外网构建；打包发行时可传 `-DPHASAR_USE_SYSTEM_DEPS=ON` 改用系统/Homebrew 包 |
| **OpenMP** | 可选（默认开） | GCC 自带 | 可选 `brew install libomp` | macOS 自动探测 `/opt/homebrew/opt/libomp` 和 `/usr/local/opt/libomp`；找不到时**自动优雅降级单线程，绝不中断编译** |
| **自研 C11 PGPLOT** | **内置离线（`third_party/pgplot/`）** | 无需安装（可选 `libpng-dev`/`libsdl2-dev`/`libfreetype-dev`） | 无需安装（可选 `brew install sdl2 libpng freetype`） | `-DPHASAR_WITH_PGPLOT=ON`（默认开；HPC 无头环境可关 `OFF`） |
| **SDL2 + OpenGL + ImGui/ImPlot** | 可选 | `libsdl2-dev libgl-dev` | `brew install sdl2` + 系统 `-framework OpenGL` | `-DPHASAR_WITH_GUI=OFF`（开启时自动 FetchContent ImGui/ImPlot） |

### 9.2 跨平台细节（消灭常见 macOS / Linux 坑）
1. **RPATH 自包含**：
   - Linux 设置 `CMAKE_INSTALL_RPATH "$ORIGIN/../${CMAKE_INSTALL_LIBDIR}"`；
   - macOS 设置 `CMAKE_INSTALL_RPATH "@loader_path/../${CMAKE_INSTALL_LIBDIR}"` 与 `CMAKE_MACOSX_RPATH ON`；
   - 安装后直接运行 `phasar`，**无需手动设置 `LD_LIBRARY_PATH` / `DYLD_LIBRARY_PATH`**。
2. **CMake Presets（`CMakePresets.json`）**：
   - 内置 `release`、`debug`、`asan`、`linux-full`、`macos-release` 预设，避免用户记长串 `-D` 参数。
3. **标准安装产物（`GNUInstallDirs`）**：
   ```text
   <prefix>/
   ├── bin/phasar
   ├── lib/libphasar_{core,io,ops,rfi,...}.{so,dylib,a}
   ├── include/phasar/{core,io,ops,rfi,...}/*.hpp
   ├── lib/cmake/phasar/phasarConfig.cmake      # 支持下游 find_package(phasar REQUIRED)
   └── lib/pkgconfig/phasar.pc                  # 支持 pkg-config --cflags --libs phasar
   ```

### 9.3 一键安装方式

- **Linux（Debian / Ubuntu / Deepin）**：
  ```bash
  sudo apt install cmake g++ pkg-config libcfitsio-dev
  cmake --preset release
  cmake --build --preset release -j
  ctest --preset release
  sudo cmake --install build/release
  ```
  同时内置 **CPack**，一行打发行包（沿用自研 PGPLOT 的打包习惯）：
  ```bash
  cd build/release && cpack -G DEB   # 生成 phasar_<ver>.deb & phasar-dev_<ver>.deb
  cpack -G RPM && cpack -G TXZ
  ```

- **macOS（Apple Silicon M1–M4 & Intel）**：
  ```bash
  brew install cmake pkg-config cfitsio          # 必选；可选补装 libomp sdl2 spdlog
  cmake --preset release
  cmake --build --preset release -j
  ctest --preset release
  cmake --install build/release --prefix /usr/local
  ```
  后续发布后提供 `packaging/homebrew/phasar.rb`，支持最终用户一键 `brew install phasar`。

- **持续集成（GitHub Actions）**：
  - 矩阵覆盖 `ubuntu-latest`（GCC 12 + Clang 16）与 `macos-14`（Apple Clang arm64），自动执行构建、Catch2 单测、ASan/UBSan 与打包校验。

---

## 10. 分阶段实施路线与黄金验收门禁

以本机已安装的 `/home/zhangyazhou/Pulsar/bin/{vap,psredit,pam,pat,pac}` 作为数值对照基准（Golden Oracle），小步快跑、每阶段可编译可测：

| 阶段 | 交付模块与功能 | 验收门禁 |
| :--- | :--- | :--- |
| **M0 底座** | CMake + `CMakePresets.json` + `phasar_core`（`MJD`/`AlignedBuffer`/`TensorView`/`Archive`/`ExtensionStore`/`Error`/`phasar::log`）+ Catch2 单测 | Linux 编译通过，单测全绿，ASan/UBSan 零告警，日志分级与 `stderr` 隔离验证通过 |
| **P1A PSRFITS I/O** | `phasar_io`（`CodecRegistry` + `PsrfitsCodec` + `FitsHduHandler` + 未知 HDU 透传）+ CLI `inspect`/`edit` | 读写往返与本机 `vap`/`psredit` 逐项一致；`INT16` 误差 ≤ 1 LSB；未知扩展 HDU 无损保留 |
| **P1B 核心算子** | `phasar_ops`（PocketFFT + 可选 FFTW3f、`rotate`、`dedisperse`、`f/t/p/bscrunch`、`remove_baseline`、`merge`/`split`、`pipeline`）+ CLI `process`/`merge`/`split` | **Golden Suite**：对比本机 `pam -DFTp` 等组合命令，轮廓相对误差 $< 10^{-6}$，处理耗时与内存分配显著优于原版 |
| **P1C RFI 模块** | `phasar_rfi`（`TimeFrequencyMask`、中值/IQR、`SumThreshold`、手动屏蔽）+ CLI `zap` | 合成 RFI 检出率达标，零权重通道在全链路严格排除 |
| **P1.5 出版绘图** | `phasar_plot`（可选接入自研 C11 PGPLOT）+ CLI `plot` | 可输出 `/SDL` 窗、抗锯齿 `/PNG`、矢量 `/PDF`、`/LATEX`；关闭选项时核心零依赖 |
| **P2 测时/偏振/Python** | `phasar_timing`（纯 C++ Polyco/T2Predict + PGS/FDM `.tim`）+ `phasar_pol`（Stokes/RM/噪声管与通量定标）+ `pybind11` 零拷贝包 | 对标 `pat`/`pac`/`rmfit` 数值一致；`pip install -e .` 可在 Python 零拷贝读写 `Archive` |
| **P3 现代工作台与高阶模型** | `phasar_gui`（Dear ImGui + ImPlot 交互工作台）+ `Ceres` 偏振测量方程 + 按需新增 Codec 插件（如 HDF5） | 60fps 交互消 RFI 并导出复现命令；全偏振测量方程收敛对标 `pcm`/`mtm` |
