# Phasar 操作手册

本文档列出 Phasar 全部 25 个 `psr*` 命令行工具，按功能分组说明用途、关键选项与典型用法。每个工具都标注了它替代的 PSRCHIVE 对应命令。

---

## 目录

1. [数据查看与编辑](#1-数据查看与编辑)
2. [数据预处理](#2-数据预处理)
3. [RFI 消干扰](#3-rfi-消干扰)
4. [合并与拆分](#4-合并与拆分)
5. [测时与预测](#5-测时与预测)
6. [偏振与定标](#6-偏振与定标)
7. [信号分析与统计](#7-信号分析与统计)
8. [绘图与可视化](#8-绘图与可视化)
9. [通用选项](#9-通用选项)

---

## 1. 数据查看与编辑

### psrinspect — 查看档案元数据与物理状态

**替代**：`vap`、`psrstat`、`vip`

```bash
# 表格输出（默认列）
psrinspect obs.fits

# 自定义列
psrinspect -c file,name,nsub,nbin,freq,bw,dm,snr obs1.fits obs2.fits

# JSON 格式
psrinspect --json obs.fits

# 仅头信息（不加载轮廓数据，极快）
psrinspect -q obs.fits
```

| 选项 | 说明 |
|:---|:---|
| `-c,--columns` | 逗号分隔的字段列表（默认 `file,name,nsub,npol,nchan,nbin,freq,bw,dm,length,state,dedisp`） |
| `--json` | 输出结构化 JSON |
| `--no-header` | 不打印表头 |
| `-q` | 静默模式（仅 stderr 输出错误） |

---

### psrstat — 积分轮廓统计与脉冲宽度

**替代**：`psrstat`（轮廓属性部分）

```bash
# 默认列（S/N、峰值、通量、W50、W10 等）
psrstat obs.fits

# 自定义列
psrstat -c file,name,snr,peak,peak_phase,w50,w10 obs.fits

# 指定离脉冲基线比例
psrstat --duty-cycle 0.2 obs.fits
```

| 选项 | 说明 |
|:---|:---|
| `-c,--columns` | 可选字段：`file,name,nsub,npol,nchan,nbin,profiles,snr,peak,peak_phase,mean,rms,baseline,offpulse_rms,flux,weq,w50,w10` |
| `--no-header` | 不打印表头 |
| `--duty-cycle` | 离脉冲基线占空比（默认 0.15） |

**宽度定义**：
- `w50`：半高全宽（峰值 50% 处的宽度，线性插值）
- `w10`：十分之一峰值宽度
- `weq`：等效宽度 = 积分超出量 / 峰值超出量

---

### psredit — 修改元数据字段

**替代**：`psredit`

```bash
# 修改单个字段
psredit obs.fits -c dm=26.764 -o fixed.fits

# 批量修改
psredit obs.fits -c name=J0437-4715,rm=-1.5,freq=1400 -o fixed.fits

# 原地修改
psredit obs.fits -m -c dm=26.764
```

| 选项 | 说明 |
|:---|:---|
| `-c` | `key=value` 对，支持：`dm, rm, name, freq, bw, state, scale, site, telescope, observer, projid, mode, rcvr, be` |
| `-o,--output` | 输出文件路径 |
| `-m,--in-place` | 原地修改 |
| `-f,--force` | 覆盖已存在文件 |

---

## 2. 数据预处理

### psrprocess — 综合预处理管线

**替代**：`pam`、`psrsh`（部分）

```bash
# 消色散 + 频率压缩 + 时间压缩 + 偏振压缩
psrprocess obs.fits -D -F -T -p -o obs.DFTp

# 用 JSON 管线文件
psrprocess obs.fits --pipeline recipe.json -o obs.proc.fits

# 仅消色散，保持其他维度
psrprocess obs.fits -D -o dedisp.fits
```

| 选项 | 说明 |
|:---|:---|
| `-D,--dedisperse` | 消色散 |
| `-F,--fscrunch` | 频率压缩（所有通道 → 1） |
| `-T,--tscrunch` | 时间压缩（所有子积分 → 1） |
| `-p,--pscrunch` | 偏振压缩（4 偏振 → 总强度） |
| `-b,--bscrunch` | 相位压缩 |
| `-r,--remove-baseline` | 扣除基线 |
| `--pipeline` | JSON 管线文件路径 |
| `-o,--output` | 输出路径 |
| `-m,--in-place` | 原地修改 |

---

### psrsmooth — 轮廓平滑降噪

**替代**：`psrsmooth`

```bash
# 自适应傅里叶（sinc）平滑（默认）
psrsmooth obs.fits -o obs.sm

# 高斯核平滑
psrsmooth obs.fits --method gaussian --sigma 2.0 -o obs.sm

# 方波滑动平均
psrsmooth obs.fits --method boxcar --width 5 -o obs.sm

# 归一化 + 打印谐波数
psrsmooth obs.fits -n -H
```

| 选项 | 说明 |
|:---|:---|
| `--method` | `sinc`（自适应傅里叶，默认）、`gaussian`、`boxcar` |
| `--sigma` | 高斯核标准差（相位箱数，默认 1.0） |
| `--width` | 方波宽度（相位箱数，默认 3） |
| `--min-harmonics` | sinc 保留的最少谐波数（默认 2） |
| `--noise-band` | sinc 估算噪声功率用的最高频谐波比例（默认 0.3） |
| `-n,--normalize` | 按 DC 中心化平方和归一化 |
| `-H,--print-harmonics` | 仅打印每个 (subint, channel) 的保留谐波数（不写输出） |
| `-e,--ext` | 输出扩展名（默认 `sm`） |
| `-o,--output` | 输出路径 |

---

### psrreslice — 全局相位旋转

**替代**：`reslice`

```bash
# 所有子积分右移 0.1 个周期
psrreslice obs.fits -p 0.1 -o shifted.fits

# 原地旋转
psrreslice obs.fits -p -0.05 -m -f
```

| 选项 | 说明 |
|:---|:---|
| `-p,--phase` | 相位偏移（turns，正 = 脉冲左移） |
| `-o,--output` | 输出路径 |
| `-m,--in-place` | 原地修改 |
| `-f,--force` | 覆盖 |

---

## 3. RFI 消干扰

### psrzap — 自动与手动 RFI 剔除

**替代**：`paz`、`psrzap`

```bash
# 中值检测 + IQR 检测
psrzap obs.fits --median --iqr -e zap

# SumThreshold 二维检测
psrzap obs.fits --sum-threshold -e zap

# 边缘通道裁剪
psrzap obs.fits --edge 0.05 -e zap

# 指定频段剔除
psrzap obs.fits --freq 1200:1220 -e zap
```

| 选项 | 说明 |
|:---|:---|
| `--median` | 中值滤波检测（标记偏离通道中值的数据） |
| `--iqr` | IQR 检测（四分位距阈值） |
| `--sum-threshold` | 二维 SumThreshold 检测 |
| `--edge` | 边缘通道比例裁剪 |
| `--freq` | 指定频段剔除（`freq_low:freq_high` MHz） |
| `-e,--ext` | 输出扩展名（如 `zap`） |
| `-o,--output` | 输出路径 |
| `-m,--in-place` | 原地修改 |

---

## 4. 合并与拆分

### psrmerge — 时间/频率维合并

**替代**：`psradd`

```bash
# 按时间拼接
psrmerge part1.fits part2.fits -o combined.fits

# 按频率拼接
psrmerge --freq part1.fits part2.fits -o combined.fits
```

| 选项 | 说明 |
|:---|:---|
| `--freq` | 按频率维度拼接（默认：按时间） |
| `--no-sort` | 不按历元排序（仅时间拼接） |
| `-o,--output` | 输出路径 |
| `-f,--force` | 覆盖 |

---

### psrsplit — 时间/频率维拆分

**替代**：`psrsplit`

```bash
# 按时间拆分（每 4 个子积分一个文件）
psrsplit obs.fits --nsub 4 -o chunk

# 按频率拆分
psrsplit obs.fits --nchan 8 -o chunk
```

| 选项 | 说明 |
|:---|:---|
| `--nsub` | 每块子积分数 |
| `--nchan` | 每块通道数 |
| `-o` | 输出前缀（生成 `prefix_000.fits` 等） |

---

## 5. 测时与预测

### psrpredict — 生成相位预测器

**替代**：tempo `-pred`

```bash
# 生成 TEMPO1 polyco 文本
psrpredict obs.fits -p ephemeris.par -o polyco.dat

# 生成 tempo2 T2PREDICT ChebyModelSet（--format cheby）
psrpredict obs.fits -p ephemeris.par --format cheby -o predictor.dat

# 将 POLYCO 表写入档案
psrpredict obs.fits -p ephemeris.par --apply obs_with_polyco.fits
```

| 选项 | 说明 |
|:---|:---|
| `-p,--par` | `.par` 星历文件 |
| `-o,--output` | 输出文本路径 |
| `--apply` | 将预测器写入 PSRFITS 档案 |
| `--format` | `polyco`（TEMPO1 文本）或 `cheby`（tempo2 ChebyModelSet） |
| `--site` | 观测站名称（内置表查询） |
| `--site-xyz` | 观测站 ITRF 坐标 `x,y,z`（km） |
| `--ephemeris` | JPL SPK 行星历路径（默认 `de421.bsp`） |
| `--nspan` | 每块 polyco 有效时长（分钟，默认 120） |
| `--ncoef` | 每块系数个数（2..15，默认 15） |
| `--freq` | 参考频率（MHz） |
| `--freq-range` | cheby 频率范围 `lo hi`（MHz） |
| `--dut1` | UT1−UTC（秒，默认 0） |
| `--clock-file` | 观测站钟差改正表（可多次指定以串联） |
| `--no-shapiro` | 禁用太阳系 Shapiro 延迟 |
| `--no-solar-wind` | 禁用球对称太阳风延迟 |
| `-q` | 静默模式 |

---

### psrtoa — 脉冲到达时间测量

**替代**：`pat`

```bash
# 测量 TOA，输出 tempo2 格式 .tim 文件
psrtoa obs.ar -s template.ar -o obs.tim

# 限制拟合谐波数
psrtoa obs.ar -s template.ar -n 64 -o obs.tim

# 打印到 stdout
psrtoa obs.ar -s template.ar
```

| 选项 | 说明 |
|:---|:---|
| `-s,--template` | 标准轮廓档案（或与观测档案相同） |
| `-o,--output` | `.tim` 文件路径 |
| `-n,--harmonics` | 拟合最大谐波数（0 = 全部） |
| `--format` | 输出格式：`tempo2`（默认）或 `format1` |
| `--no-be-delay` | 不加 PSRFITS BE_DELAY 到到达时间 |
| `--duty-cycle` | 离脉冲基线占空比 |

---

### psrfit — 测时模型拟合

**替代**：tempo 拟合步骤

```bash
# 从多个档案拟合 offset / F0 / F1 / DM 改正
psrfit obs1.ar obs2.ar -o updated.par

# 从 .tim 文件拟合
psrfit --tim toas.tim -p ephemeris.par -o updated.par

# 只拟合 DM，不拟合 F1
psrfit obs.ar --no-f1 --fit-dm -o updated.par
```

| 选项 | 说明 |
|:---|:---|
| `-p,--par` | `.par` 文件（默认：从第一个档案的 PSRPARAM 读取） |
| `--tim` | 从 `.tim` 文件读 TOA（替代档案模式） |
| `-o,--output` | 输出 `.par` 路径 |
| `--no-offset` | 不拟合相位偏置 |
| `--no-f1` | 不拟合 F1 |
| `--fit-dm` | 拟合 DM 改正 |
| `--sigma-clip` | σ 剔除阈值（默认 3.0） |

---

### psrdnu — 频率偏移搜索

**替代**：`psrdnu`

```bash
# 搜索最优频率偏移（等价于细步 DM 搜索）
psrdnu obs.fits -n 50

# 指定基线占空比
psrdnu obs.fits -n 100 -d 0.2
```

| 选项 | 说明 |
|:---|:---|
| `-n,--trials` | 试验步数（默认 100，覆盖 ±0.5 通道带宽） |
| `-d,--duty-cycle` | 离线脉冲基线比例 |

输出格式：`# frequency_offset snr` 行。

---

## 6. 偏振与定标

### psrcal — 单轴噪声二极管定标

**替代**：`pac`（单轴模式）

```bash
# 估计差分增益与相位，应用到脉泽档案
psrcal pulsar.ar --cal cal_on.ar --cal-off cal_off.ar -o cal.ar

# 仅打印估计值（JSON 行）
psrcal pulsar.ar --cal cal_on.ar --estimate-only
```

| 选项 | 说明 |
|:---|:---|
| `--cal` | CAL-ON 档案 |
| `--cal-off` | CAL-OFF 档案（省略时假定 `--cal` 已做完差谱） |
| `-o,--output` | 定标后档案路径 |
| `-m,--in-place` | 原地修改 |
| `--estimate-only` | 仅打印每通道差分增益/相位 |
| `--duty-cycle` | 离脉冲基线占空比 |

---

### psrpac — 全偏振/通量定标

**替代**：`pac`（完整）+ `fluxcal`

```bash
# 从 CAL 数据估计接收机参数并校正
psrpac pulsar.ar --cal cal_on.ar --cal-off cal_off.ar -o cal.ar

# 保存估计参数到 JSON 文件
psrpac pulsar.ar --cal cal_on.ar --save-model params.json --estimate-only

# 从已保存的模型文件校正
psrpac pulsar.ar --model params.json -o cal.ar

# 同时做通量定标（标准源 10 Jy @ 1400 MHz，幂律指数 -0.7）
psrpac pulsar.ar --model params.json --flux-cal std.ar \
       --flux-jy 10.0 --flux-alpha -0.7 -o cal.ar
```

| 选项 | 说明 |
|:---|:---|
| `--cal` | CAL-ON 档案 |
| `--cal-off` | CAL-OFF 档案 |
| `--model` | 预计算的接收机模型 JSON 文件 |
| `--save-model` | 将估计的接收机参数写入 JSON |
| `--estimate-only` | 仅打印/保存估计值（不校正） |
| `--flux-cal` | 通量定标用的标准源档案 |
| `--flux-jy` | 标准源已知流量密度（Jy） |
| `--flux-ref-freq` | 标准源流量参考频率（MHz，默认 1400） |
| `--flux-alpha` | 标准源幂律谱指数（默认 0） |
| `-o,--output` | 校正后档案路径 |
| `-m,--in-place` | 原地修改 |
| `--duty-cycle` | 离脉冲基线占空比 |

---

### psrrm — 法拉第 RM 搜索与校正

**替代**：`rmfit`

```bash
# RM 合成搜索（默认 -2000 到 2000 rad/m²）
psrrm obs.fits

# 指定搜索范围
psrrm obs.fits --rm-min -500 --rm-max 500 --rm-step 0.5

# 用已知 RM 直接校正
psrrm obs.fits --rm -23.5 -o defarad.fits
```

| 选项 | 说明 |
|:---|:---|
| `--rm-min/max/step` | RM 搜索范围和步长 |
| `--rm` | 跳过搜索，直接使用此 RM 值校正 |
| `--ref-freq` | 校正参考频率（MHz，默认波段中心） |
| `-o,--output` | 输出路径 |
| `-m,--in-place` | 原地修改 |

---

## 7. 信号分析与统计

### psrspa — 单脉冲分析与巨脉冲检测

**替代**：`spa`

```bash
# 总流量法测每子积分的脉冲流量，阈值系数 5
psrspa obs.fits -g 5

# 峰值法 + 相位窗口
psrspa obs.fits -m peak -p 0.3 -w 0.05

# 对数尺度直方图
psrspa obs.fits -l -b 50
```

| 选项 | 说明 |
|:---|:---|
| `-m,--method` | `total`（总流量）、`peak`（峰值）、`phase`（固定相位窗口） |
| `-g,--factor` | 巨脉冲阈值系数（默认为均值归一化后 flux 的倍数，默认 5） |
| `-n,--norm` | 流量归一化因子（默认：脉冲均值） |
| `--offset` | 归一化后加性偏置 |
| `-p,--phase` | 相位中心（turns，0..1） |
| `-w,--width` | 相位窗口宽度（turns） |
| `-b,--bins` | 直方图箱数（默认 30） |
| `-l,--log` | 对数尺度直方图 |
| `--duty-cycle` | 离脉冲基线占空比 |

输出：脉冲数、均值流量、检测阈值、巨脉冲列表、概率直方图。

---

### psrpca — 脉冲序列主成分分析

**替代**：`psrpca`

```bash
# 前 5 个主成分
psrpca obs.fits -k 5

# 输出特征轮廓和系数到文件
psrpca obs.fits -k 3 -o eigprof.txt -c coeffs.txt
```

| 选项 | 说明 |
|:---|:---|
| `-k,--components` | 特征轮廓数（默认 5） |
| `--max-iterations` | 子空间迭代上限（默认 200） |
| `--tolerance` | 特征值收敛容差（默认 1e-9） |
| `--no-mean` | 不减去平均轮廓 |
| `-o,--output` | 特征轮廓表文件 |
| `-c,--coefficients` | 系数文件 |

---

### psrsp — 频谱功率

**替代**：`psrsp`

```bash
# 总流谱 + 逐相位箱频谱斜率
psrsp obs.fits

# 输出到文件
psrsp obs.fits -o myspec
# → 生成 myspec_total_flux.txt 和 myspec_bin_flux.txt
```

| 选项 | 说明 |
|:---|:---|
| `-o,--output` | 输出文件前缀（生成 `<prefix>_total_flux.txt` 和 `<prefix>_bin_flux.txt`） |
| `-d,--duty-cycle` | 离脉冲基线占空比 |

输出内容：
- **总流谱**：`freq flux flux_error`，每通道一个数据点
- **频谱斜率**：`phase slope slope_error intercept`，每相位箱一个数据点（加权线性拟合频率−振幅斜率）

---

### psrflux — 动态谱

**替代**：`psrflux`

```bash
# 自标准（档案自身积分轮廓为标准）
psrflux obs.fits -o flux.ds

# 指定外部标准档案
psrflux obs.fits -s standard.ar -o flux.ds

# 全局对齐模式（消色散后对齐标准一次，默认）
psrflux obs.fits -a global -o flux.ds

# 逐剖面平移拟合
psrflux obs.fits -a each -o flux.ds
```

| 选项 | 说明 |
|:---|:---|
| `-s,--standard` | 标准轮廓档案（默认：自标准） |
| `-a,--align` | 对齐模式：`global`（全局对齐一次）、`each`（逐剖面耦合平移）、`none`（仅消色散） |
| `-e,--ext` | 输出扩展名（默认 `ds`） |
| `-o,--output` | 输出文本文件路径 |
| `--duty-cycle` | 离脉冲基线占空比 |

输出列：`isub ichan time(min) freq(MHz) flux flux_err`。

---

### psrdiff — 档案逐轮廓比较

**替代**：`psrdiff`

```bash
# 比较两个档案（第一个为参考）
psrdiff ref.ar data.ar

# 用 -s 指定参考
psrdiff -s ref.ar data1.ar data2.ar

# 按噪声方差加权 + 按偏振分解
psrdiff -W --per-pol ref.ar data.ar
```

| 选项 | 说明 |
|:---|:---|
| `-s,--standard` | 参考档案（此时位置参数为数据档案） |
| `-W,--weighted` | 按离脉冲基线方差加权（psrdiff -W） |
| `--per-pol` | 打印按偏振分解 |
| `--per-chan` | 打印按频率通道分解 |
| `--duty-cycle` | 离脉冲基线占空比 |

输出：约化卡方、RMS 差异、最大 bins 差异、比较的剖面对数。

---

### psrdm — DM 搜索

**替代**：`pdmp`（DM 扫描部分）

```bash
# 搜索最优 DM
psrdm obs.fits --dm-min 0 --dm-max 500 --dm-step 1.0
```

| 选项 | 说明 |
|:---|:---|
| `--dm-min/max/step` | DM 搜索范围与步长 |

输出：`# best_dm = ... S/N = ...` 以及每步的 DM 与 S/N 值。

---

## 8. 绘图与可视化

### psrplot — 出版级静态出图

**替代**：`pav`、`psrplot`

```bash
# 交互式 /SDL 窗口（默认 2×2 总览）
psrplot obs.fits -D

# 总览图输出到 PDF
psrplot obs.fits -D --kind summary -o fig.pdf

# 偏振图（I, L, V + 偏振角）
psrplot obs.fits -D --kind pol -o pol.png

# 频率-相位热图
psrplot obs.fits -D --kind freq -o freqphase.pdf

# 彩色图配色
psrplot obs.fits -D --cmap viridis -o fig.png
```

| 选项 | 说明 |
|:---|:---|
| `-k,--kind` | `summary`（2×2）、`profile`、`pol`、`freq`、`time`、`dynspec` |
| `--cmap` | 2D 配色：`viridis`、`inferno`、`gray`、`heat` |
| `-o,--output` | 输出文件（`.pdf`/`.png`/`.ps`/`.tex`） |
| `-d,--device` | 显式 PGPLOT 设备（如 `/SDL`、`a.pdf/PDF`） |
| `-D,--dedisperse` | 绘图前消色散 |
| `--remove-baseline` | 绘图前扣除基线 |
| `--dark` | 暗色背景主题 |
| `--width` | 画布宽度（英寸，默认 10.0） |
| `--aspect` | 高宽比（默认 0.72） |

---

### psrpazi — 交互式 RFI 消干扰器

**替代**：`pazi`

```bash
psrpazi obs.fits
```

键盘操作（PGPLOT 窗口）：

| 按键 | 功能 |
|:---|:---|
| `f` | 频率-相位模式 |
| `t` | 时间-相位模式 |
| `b` | 相位箱编辑模式 |
| `a` | 切换全部子积分/通道累计视图 |
| `u` | 撤销上一次操作 |
| `鼠标右键` | 框选/点击屏蔽 RFI 区域 |
| `s` | 保存当前屏蔽状态 |
| `q` | 退出 |

---

### psrgui — 现代交互式工作台

**替代**：`pazi`、`paas`、`pdmp`（部分）

```bash
psrgui obs.fits
```

Dear ImGui + ImPlot 图形界面，支持：
- 热图框选 RFI 区域
- 实时 DM 预览、消色散
- 中值 / IQR / SumThreshold 自动 RFI 检测
- 撤销/重做（Ctrl+Z / Ctrl+Y）
- 保存（Ctrl+S）

---

## 9. 通用选项

所有 `psr*` 命令共享以下选项：

| 选项 | 说明 |
|:---|:---|
| `-q,--quiet` | 静默模式，stderr 仅输出错误 |
| `-v,--verbose` | 增加冗余度（`-v` = debug，`-vv` = trace） |
| `-V,--version` | 打印版本号 |
| `--log-level` | 日志级别：`trace|debug|info|warn|error|critical|off`，支持按模块覆盖（如 `io.psrfits:debug,ops:warn`） |
| `--log-file` | 同时写入滚动日志文件 |
| `--no-color` | 禁用彩色 stderr 输出 |

环境变量：

| 变量 | 说明 |
|:---|:---|
| `PHASAR_LOG_LEVEL` | 默认日志级别（与 `--log-level` 格式相同） |
| `PHASAR_EPHEMERIS` | JPL SPK 行星历路径（`psrpredict` 使用） |