# PGPLOT（C11 重写版）

[English](README.md) | **中文**

PGPLOT 图形子程序库的 **纯 C11 重写**，API 与原版 [PGPLOT 5.2.2](https://astro.caltech.edu/~tjp/pgplot/)（源码基线：[pgplot-autotool](https://github.com/djerius/pgplot-autotool) 5.2.2-9）兼容：

- **C 接口**：110 个 `cpg*` 函数（`cpgplot.h`），签名与原版逐一致
- **Fortran 接口**：导出 gfortran ABI 符号（`pgline_`、`grclip_` 等），现有 Fortran 程序**不改一行代码**即可链接

不再需要 Fortran 编译器或 libgfortran 运行时。CMake 管理构建，Linux / macOS 原生支持。

## 亮点

- **所有栅格输出现代化**（PNG / PPM / SDL / XWINDOW）：解析覆盖率抗锯齿线条、精确多边形填充、亚像素定位 + Lanczos 缩放的文字——出图质量对标 matplotlib
- **多语言 UTF-8 文字**：中文、日文、韩文、俄文、希腊文……同图混排，缺字时 fontconfig 自动发现后备字体
- **灵活的字体定制**：字体家族、四种样式分别指定、单文件覆盖——各一个环境变量
- **矢量输出**：PDF、PostScript，以及可被 LaTeX 直接排版的 /LATEX 驱动（原生字体、`\rotatebox` 标签）
- **API 兼容**：110 个 `cpg*` 函数 + gfortran ABI，现有 C / Fortran 程序重新链接即可
- **修复原版缺陷**，同时保持行为兼容（每个修复都有提交与文档说明）

## 状态

核心重写已完成并通过验证：

| 验证项 | 结果 |
|---|---|
| 原版 17 个 Fortran demo（pgdemo1~17）链接新库运行 | 全部通过 |
| 驱动调用逐操作码计数对比（`PGPLOT_DEBUG`） | 17/17 与原版一致 |
| PostScript / PNG 输出 golden 文件对比 | 逐字节一致（归一化日期行后） |
| 单元测试（字符串语义 / 字体数据 / 双库对照 / 原生文字） | CTest 5/6（第六个 pgmatch 需可选的参考 Fortran 库） |

详见 [docs/DESIGN.md](docs/DESIGN.md)（架构与技术方案）与 [docs/devlog.md](docs/devlog.md)（开发日志）。

## 输出效果：与原版一致——并修掉了原版的 bug

下图由**同一份示例源码**生成，分别链接本库与原版 Fortran PGPLOT 5.2.2，
在同一 `/png` 设备、同一尺寸（850 × 680）下渲染。

**`example_showcase`——高精细复合示例：曼德博逃逸时间图（311 × 233 平滑
彩虹渐变）叠加 30 层细等值线、混沌点逃逸轨道虚线和右缘色条：**

![showcase 示例：本项目 vs 原版](docs/images/compare_showcase.png)

同一示例由本库渲染的 1700 × 1360 高清单图——超过原版 1024 像素行限制的
图像行按协议分块发送、一个像素不丢：

![showcase 1700 x 1360 高清](docs/images/showcase_hd.png)

**`example_fonts`——四种字体样式：本项目的原生轮廓文字 vs 原版 Hershey 笔画：**

![fonts 示例：本项目 vs 原版](docs/images/compare_fonts.png)

**`example_contour`——等值线几何完全一致，本项目一侧使用原生轮廓文字：**

![contour 示例：本项目 vs 原版](docs/images/compare_contour.png)

**放大看渲染质量。** 文字使用真正的轮廓字体（支持原生文字的驱动默认开启），
光栅/窗口驱动的所有线条经过解析抗锯齿引擎与线性光空间混合；原版则是硬像素
锯齿 + 笔画字体：

![渲染质量对比：原生文字与抗锯齿](docs/images/compare_quality.png)

## 相对原版的增强

| | 原版 Fortran PGPLOT 5.2.2 | 本项目 |
|---|---|---|
| 构建系统 | imake/autotools + Fortran 编译器 | CMake，任意 C11 编译器 |
| 运行时依赖 | 始终加载 libgfortran | 仅 libc + libm；libpng / SDL2 / X11 / FreeType 全部可选 |
| `/PDF` 输出 | 无（仅 PostScript） | 原生矢量 PDF 1.4，多页，文字可选可复制（`PGPLOT_NATIVE_TEXT`）|
| 交互窗口 | 仅 X11（需 X server + pgxwin_server 守护进程）| `/SDL`：一份 SDL2 代码，Linux 与 **macOS** 原生（无需 XQuartz）；`/XWINDOW` 单进程、无守护进程；`/WG` Windows 原生 Win32 GDI（无需额外库） |
| 轮廓文字 | 无 | PNG/SDL/XW/WG 支持 FreeType；PDF/PS 使用标准 14 字体 |
| 'P' 设备上超过 1024 像素宽的图像 | 列被静默丢弃 | 行分段发送，像素不丢（见上方图集）|
| 文字 | 仅 Hershey 笔画字体 | Hershey（默认，逐字节兼容）+ 可选原生轮廓文字 |
| 测试 | — | CTest 套件，含与原版库双链接对照的验收门 |
| 调试 | — | `PGPLOT_DEBUG` 逐操作码调用计数、`/NULL` 设备 |
| 文档 | 手册（外部）| 仓库内 `docs/DESIGN.md`、`docs/api.md`、`docs/devlog.md` |

## 构建与安装

依赖：CMake ≥ 3.16、C11 编译器。可选：libpng（PNG 驱动）、SDL2（交互窗口）、X11（X11 驱动）、FreeType（PNG/SDL/XW 轮廓文字）。

Debian/Ubuntu 安装可选依赖：

```bash
sudo apt install libpng-dev libsdl2-dev libx11-dev libfreetype-dev
```

各项均可选——缺失时 CMake 自动关闭对应驱动。如需编译 Fortran 示例，另装 `gfortran`。

```bash
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j$(nproc)
ctest --test-dir build          # 单元测试
cmake --install build --prefix /usr/local
```

安装内容：

```
include/pgplot/cpgplot.h       # C 接口头文件
include/pgplot/driver.h        # 驱动协议头（用于编写自定义驱动）
lib/libpgplot.so               # 全部符号：cpg* + pg*_ + gr*_ + 设备驱动
lib/libpgplot.a                # 静态库
lib/libcpgplot.so              # 兼容符号链接 → libpgplot.so
                               #   （旧构建脚本的 -lcpgplot 无需修改）
libexec/pgplot/grfont.dat      # Hershey 字体数据
libexec/pgplot/rgb.txt         # 颜色名数据库
lib/pkgconfig/{pgplot,cpgplot}.pc
```

CMake 选项（探测失败会自动关闭）：

| 选项 | 默认 | 说明 |
|---|---|---|
| `PGPLOT_BUILD_SHARED` / `PGPLOT_BUILD_STATIC` | ON | 动态/静态库 |
| `PGPLOT_FORTRAN_ABI` | ON | 导出 `pg*_`/`gr*_` Fortran ABI 符号 |
| `PGPLOT_WITH_SDL` | ON | `/SDL` 交互窗口驱动（Linux+macOS，需 SDL2）|
| `PGPLOT_WITH_WG` | ON（Windows）| `/WG` 交互窗口驱动（Windows，纯 Win32 GDI——零依赖）|
| `PGPLOT_WITH_PNG` | ON | `/PNG`、`/TPNG` 驱动（需 libpng）|
| `PGPLOT_WITH_X11` | ON | X11 驱动 `/XWINDOW`、`/XSERVE`（需 libX11）|

## 使用

### C

```c
#include <math.h>
#include <cpgplot.h>          /* 或 <pgplot/cpgplot.h>，取决于 -I 路径 */

int main(void)
{
    int id = cpgopen("/ps");              /* 打开设备；失败返回 ≤0 */
    if (id <= 0) return 1;

    cpgenv(0.0f, 10.0f, -1.0f, 1.0f, 0, 0);
    cpglab("x", "sin(x)", "示例");
    float x[100], y[100];
    for (int i = 0; i < 100; i++) {
        x[i] = 0.1f * i;
        y[i] = sinf(x[i]);
    }
    cpgline(100, x, y);
    cpgclos();
    return 0;
}
```

```bash
cc demo.c -o demo $(pkg-config --cflags --libs cpgplot) -lm
# 或：-I<prefix>/include/pgplot -lpgplot
```

完整 C API 参考、文字转义、Fortran ABI 与驱动接口见
[docs/api.md](docs/api.md)。

### Fortran（既有程序无需修改）

```fortran
      PROGRAM DEMO
      CALL PGOPEN('/ps')
      CALL PGENV(0.0, 10.0, -1.0, 1.0, 0, 0)
      CALL PGLAB('x', 'sin(x)', 'Example')
      CALL PGLINE(N, X, Y)
      CALL PGCLOS
      END
```

```bash
gfortran demo.f -o demo -L<prefix>/lib -lpgplot -lm
```

## 设备列表

| 设备 | 类型 | 说明 |
|---|---|---|
| `/NULL` | 无输出 | 测试/抑制输出（`PGPLOT_DEBUG` 可打印驱动调用计数）|
| `/PS` `/VPS` `/CPS` `/VCPS` | PostScript | 横/纵向 × 单色/彩色，默认 `pgplot.ps` |
| `/PNG` `/TPNG` | PNG | 调色板 PNG，默认 `pgplot.png`（`/TPNG` 透明背景）；多页自动编号 `_N` |
| `/PDF` | PDF | 原生矢量 PDF（PDF 1.4），默认 `pgplot.pdf`；多页输出合并为一个 PDF；本重写版新增 |
| `/PPM` `/VPPM` | PPM（P6）| 原始 RGB 位图，默认 `pgplot.ppm`；页码 `#` 或 `_N` 命名 |
| `/GIF` `/VGIF` | GIF87a | 自带 LZW，256 色调色板，默认 `pgplot.gif` |
| `/LATEX` | LaTeX | `\put`/`\line`/`\multiput` picture 环境，默认 `pgplot.tex`；文字用 LaTeX 字体排版（旋转标签需 `graphicx`），PGIMAG/PGGRAY 以矢量彩色矩形绘制（需 `xcolor`） |
| `/CGM` `/CGMD` | CGM | 计算机图形元文件（索引/直接颜色），默认 `pgplot.cgm` |
| `/XWINDOW` `/XSERVE` | X11 窗口 | Xlib，设备名与原版兼容；单进程实现（无 pgxwin_server）；需 X11。`/XSERVE` 为同一窗口的别名 |
| `/SDL` | 交互窗口 | SDL2，Linux/macOS 同一份代码（macOS 无需 XQuartz）|
| `/WG` | 交互窗口 | Windows GDI（user32/gdi32 随系统自带）：与 `/XWINDOW` 同一套光栅引擎和光标协议；`PGPLOT_WG_WIDTH/HEIGHT` 设窗口尺寸，`PGPLOT_WG_HOLD=0` 跳过关窗前的等待 |

环境变量与原版一致（`PGPLOT_DEV`、`PGPLOT_FONT`、`PGPLOT_DIR`、`PGPLOT_RGB`、`PGPLOT_PS_WIDTH/HEIGHT`、`PGPLOT_PNG_WIDTH/HEIGHT` 等）；PDF 驱动新增 `PGPLOT_PDF_WIDTH/HEIGHT`；`PGOPEN('?')` 交互选择设备。`/PNG` 驱动默认输出现代化：1700×1360 @ 170 dpi（即原版 10×8 英寸版面、两倍像素；可用 `PGPLOT_PNG_WIDTH/HEIGHT` 覆盖，dpi 随宽度等比缩放，物理宽度恒为 10 英寸），并默认抗锯齿（`PGPLOT_PNG_AA` 默认 1，`0` 关闭并保持原调色板格式；输出 RGB，`/TPNG` 为 RGBA）。

光栅/窗口引擎的覆盖率混合在**线性光空间**进行（γ=2.2，`PGPLOT_PNG_GAMMA` 可覆盖），并使用亚像素几何；矩形填充按**精确小数面积覆盖率**混合，多边形填充计算**多边形与像素的精确相交面积**（即 Agg cell 栅格器的结果，无子扫描线量化）。FreeType 文字在所有倍率下都按亚像素坐标定位（26.6 定点 delta）；超采样时还在高分辨率下无 hinting 渲染。

需要更高画质时，`PGPLOT_PNG_SUPERSAMPLE=2`（最大 4）以 2×2（或 N×N）子像素分辨率栅格化，再用可分离的 **Lanczos-3** 滤波器降采样：曲线与文字明显更平滑，渲染耗时约 4 倍；默认 `1` 关闭。

交互式 SDL 窗口会**录制绘图操作**（线、点、填充、多边形、图像行、文字字形与属性变更）；用户调整窗口大小时，按新分辨率重新栅格化整幅画面——文字与曲线保持矢量清晰，而不是拉伸位图。若录制无法使用（或上次重放后又有新的绘制），驱动回退到对保留帧做 Lanczos-3 重采样，最后才使用后端最高质量纹理过滤（`SDL_HINT_RENDER_SCALE_QUALITY=best`）。设置 `PGPLOT_SDL_REPLAY_SS=2`（最大 4）可让重放也走超采样；默认 `1` 保持缩放响应速度。

呈现时把预乘 RGBA 帧直接拷入锁定的流式纹理（整行 `memcpy`），并对窗口管理器的像素级尺寸微调跳过 CPU 重采样，1200×960 一帧仅需数毫秒。`PGPLOT_SDL_VSYNC=0` 可关闭垂直同步等待（基准测试、软件/远程渲染时有用）；默认开启 VSYNC。

图像重采样默认是最近邻（与原版一致）。设置 `PGPLOT_IMAGE_FILTER=linear`（或 `bilinear`）可在图像被缩放/旋转时对数组值做双线性插值——即 matplotlib `imshow` 式的行为；作为可选开关，默认输出保持逐字节兼容。

PGPLOT 的图像 API 按定义把数组采样到设备像素网格（没有 `imshow` 那样的插值参数）；引擎按面积正确地绘制这些像素块，超采样下最终滤波保证其边缘干净。

## 打包(deb / rpm / tgz / dmg)

CMake 构建内置 CPack 配置,两个组件:`runtime`(动态库 + 字体/颜色数据)与
`dev`(头文件、静态库、pkg-config)。正常构建后:

```sh
cd build
cpack -G DEB        # pgplot-c11_<ver>.deb + pgplot-c11-dev_<ver>.deb
cpack -G RPM        # pgplot-1.0.0-1.x86_64.rpm + pgplot-devel-...(需要 rpmbuild)
cpack -G TXZ        # 便携的 pgplot-1.0.0-Linux.tar.xz
```

### 替换系统已安装的 PGPLOT

包名是 `pgplot-c11` / `pgplot-c11-dev`,避免与发行版中 giza 提供的
`libpgplot0` 混淆。包内声明了标准的 drop-in 契约:

```
Provides/Conflicts/Replaces: pgplot5, libpgplot0, libcpgplot0
```

依赖原版 `pgplot5` 的包即可被满足,且两种实现不能共存。安装后同时提供
旧程序需要的一切:

- `libpgplot.so.5`、`libcpgplot.so.5` 符号链接(上游 soname,已链接的
  二进制可直接运行)
- `libcpgplot.a`(静态链接名)
- `/usr/include/cpgplot.h` 与 `/usr/include/pgplot/`
- `/usr/lib/pgplot5/{grfont.dat,rgb.txt}`(旧 `PGPLOT_DIR`)
- `pkg-config` 文件 `pgplot` 与 `cpgplot`

```sh
sudo apt install ./pgplot-c11_*.deb ./pgplot-c11-dev_*.deb
```

(会自动移除已安装的 `pgplot5`)。用 `pkg-config --cflags --libs cpgplot`
和普通的 `gcc prog.c -lpgplot -lm` 验证。

macOS 上 `cpack -G DragNDrop` 生成 .dmg。runtime 包在 Debian 上自动计算动
态库依赖(dpkg-shlibdeps)。包元数据(维护者、描述、release 号)在顶层
CMakeLists.txt 末尾的 CPack 块中;项目版本在根目录 `VERSION` 文件里,同时
驱动库版本、pkg-config 与包版本。

## GitHub 发布

打版本标签并推送,CI(Ubuntu + macOS)会自动构建并把 deb / rpm / txz /
dmg 挂到 Release 页面:

```sh
git tag v1.0.0
git push origin main v1.0.0
```

标签必须与根目录 `VERSION` 文件一致(v1.0.0 <-> 1.0.0)。

## 字体与原生文字

默认使用 PGPLOT 内置的 Hershey 笔画字体，输出与原版一致。`pgscf`
（C 接口 `cpgscf`）提供四种字形：`1` normal（默认）、`2` roman、`3`
italic、`4` script；字符串内也可用 `\fn`、`\fr`、`\fi`、`\fs` 临时切换。
`examples/c/fonts.c` 可生成四种字体的示例。

如需 PDF / PostScript 中使用真正的矢量轮廓字体，设置：

```sh
export PGPLOT_NATIVE_TEXT=1
```

`/PDF` 与 `/PS`（各变体）会把每个可打印 ASCII 字符交给标准字体绘制，
文字长度、对齐与文字背景框都使用同一套度量：

| `pgscf` | 原生字体 |
|---|---|
| 1 normal | Helvetica |
| 2 roman | Times-Roman |
| 3 italic | Times-Italic |
| 4 script | Times-BoldItalic（标准 14 字体中没有手写体） |

原生文字默认在支持它的设备上启用——`/PDF`、`/PS`（全部变体，base-14 字体）、
`/LATEX`（T1 PostScript 字体家族，由 LaTeX 直接排版）以及 `/PNG`、`/PPM`、
`/SDL`、`/XW`（构建时链接 FreeType 后启用，否则回退笔画）。
`PGPLOT_NATIVE_TEXT=0`（或 `NO`）可显式改回 Hershey 笔画。`/LATEX` 的旋转标
签使用 `\rotatebox`，含图像/旋转文字的文档需加载 `\usepackage{graphicx}`
（PGIMAG/PGGRAY 还需 `\usepackage{xcolor}`）。栅格驱动通
过 `fc-match` 解析字体家族的四种样式（正体/粗体/斜体/粗斜体；含静态路径
后备）。默认家族 **Inter**（宽字面、现代；自动在 Inter / Noto Sans /
DejaVu Sans 中探测已安装者），可用 `PGPLOT_FONT_FAMILY="Noto Serif"` 切
换为任意已安装家族。自定义字体文件（按优先级从高到低）：
`PGPLOT_FONT_REGULAR/_BOLD/_ITALIC/_BOLD_ITALIC` 为四种样式分别指定文
件；`PGPLOT_PNG_TTF` 指定单个文件服务全部样式；若匹配到的字库没有真正
的斜体（例如系统未安装 DejaVu Oblique），字体 3/4 会合成约 12° 倾斜，
避免与字体 1/2 看起来完全相同；驱动无法原生绘制的字符（希腊字母、标记符号、
PGPLOT 转义标记等）逐字回退到 Hershey 笔画。

### 选择字体家族

默认家族运行时自动探测（Inter → Noto Sans → DejaVu Sans，取第一个已安装
者）。要使用 fontconfig 已知的任意家族：

```sh
PGPLOT_FONT_FAMILY="Noto Serif"  ./example_formulas /png
PGPLOT_FONT_FAMILY="Liberation Sans" ./example_formulas /xwindow
```

![同一张图的三种家族](docs/images/font_families.png)

### 自定义字体文件（按样式）

完全控制——例如正文用企业字体、标题用配套粗体——把每个 `pgscf` 样式指到
各自的文件。它们优先于家族解析：

```sh
PGPLOT_FONT_REGULAR=/path/MyFont-Regular.otf         # pgscf 1
PGPLOT_FONT_BOLD=/path/MyFont-Bold.otf               # pgscf 2
PGPLOT_FONT_ITALIC=/path/MyFont-Italic.otf           # pgscf 3
PGPLOT_FONT_BOLD_ITALIC=/path/MyFont-BoldItalic.otf  # pgscf 4
./example_formulas /pdf
```

四个样式共用一个文件也可以：

```sh
PGPLOT_PNG_TTF=/path/OneFont.ttf ./example_line_plot /png
```

优先级（从高到低）：逐样式文件 → `PGPLOT_PNG_TTF` → `PGPLOT_FONT_FAMILY`
→ 自动探测默认 → 内置后备路径。（历史备注：`PGPLOT_FONT` 与此无关——它
选择字符回退笔画所用的 Hershey 笔画字库。）

### 多语言文本（UTF-8）

原生文字路径接受完整 UTF-8：配置家族覆盖到的码点经 FreeType 渲染；家族
缺少的文字（CJK、纯拉丁字体里的西里尔文……）会通过 fontconfig 字符集匹
配（`fc-match ':charset=4E2D'`）按需发现后备字体，因此中文、日文、韩文
能与拉丁、希腊、西里尔文同图渲染，无需任何配置。任何地方都缺字的字符逐
字回退到 Hershey 笔画。对齐与居中使用真实字形宽度。（复杂文字整形——阿
拉伯语连字、RTL——尚未实现。）

`example_multilang` 在一张图上渲染九种语言的标签：

![多语言标签](docs/images/multilang.png)

## 目录结构

```
src/
├── pg/            # 141 个 pg*.c 公开 API（1:1 对应原版 pg*.f）
├── grpckg/        # 98 个 gr*.c 内部层（状态/裁剪/文本/图像引擎）
├── cpg/           # 110 个 cpg* C 绑定薄包装
├── drivers/       # null / ps / png / sdl + registry.c 驱动注册表
├── font/          # 字体加载 + pgpack 打包工具 + Hershey 源数据
├── sys/           # 系统层（日期/用户名/终端）
├── pgstate.c      # 全局状态（原 COMMON 块）
├── pgstr.c        # Fortran CHARACTER 语义辅助
└── pgsys.c        # GRGENV/GRWARN/GRGFIL 系统接口
include/pgplot/    # 公共头（cpgplot.h、driver.h）+ 内部头
tests/             # 单元测试 + 新库/原版双库对照测试
```

`grfont.dat` 在构建期由 `grfont.txt` 生成并编译进库。

## 参考

- 原版 PGPLOT：<https://astro.caltech.edu/~tjp/pgplot/>
- autotools 移植版（本项目的源码基线）：<https://github.com/djerius/pgplot-autotool>
- 另一个 C 重写实现（面向 OpenGL 的现代接口）：<https://github.com/danieljprice/giza/>

## 许可证

沿用 PGPLOT 原许可条款：免费用于非商业用途，保留 Tim Pearson 及贡献者版权声明。

