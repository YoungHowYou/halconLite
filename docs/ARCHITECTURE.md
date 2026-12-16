# HalconLite 模块调用关系

本文档描述**复现工程**（不含 XL 变体、不含 XPI 插件、不含 C#/.NET 绑定）中，
每个二进制的实际调用关系。本文只维护静态架构。

所有数字来自对发行版原生 PE 的导入表/导出表静态解析，不是估算。
原版文件位于 `x64-win64/`，仓库根的 `bin` 是同一目录的本地兼容联接。

---

## 1. 总览

**复现范围：7 个产物** + 2 个内部静态库 + 4 个三方库聚合目标。
下表“导出”是原版架构基线，不表示当前实现已经覆盖这些函数。

| 产物 | 类型 | 原版导出 | 角色 | 构建范围 |
|---|---|---:|:---:|---|
| `halcon.dll` | DLL | 3353 | 核心运行时（算法库） | 默认 |
| `halconc.dll` | DLL | 4135 | C 语言绑定 | 默认 |
| `halconcpp.dll` | DLL | 14098 | C++ 语言绑定 | 默认 |
| `hdevenginecpp.dll` | DLL | 1065 | HDevelop 脚本引擎（原版含 LLVM JIT） | 默认 |
| `hrun.exe` | EXE | — | 脚本执行器 | 默认 |
| `hcomp.exe` | EXE | 251 | 扩展包编译器（独立，零 HALCON 依赖） | 默认 |
| `hinfo.exe` | EXE | 2 | 许可与环境诊断（静态并入 licensing） | 占位 |
| `hdevelop.exe` | EXE | — | IDE | 条件产物，`OFF`，需 Qt5 |

`hdevenginecpp.dll` 内部另有 104 个 `HCen*` 的 C 接口（不是独立产物）。

### 发行版另有三个组件，本工程**不复现**

| 产物 | 发行版角色 | 不复现的原因 |
|---|---|---|
| `hbench.exe` | 跨机器性能基准 | MVTec 自用测试工具；改作**验收驱动**（用原版跑我们的 DLL，见计划 §3 L4） |
| `hcheck_parallel.exe` | AOP 知识生成器 | 同上；`bin/` 里零个 `.aop` 文件，功能上非必需 |
| `hlwd.exe` | 联网许可看门狗 | 连接 MVTec 许可服务（动态加载 `libcurl`），无法也不应复现 |

三者的架构细节仍保留在本文件 §3.6 / §3.7 / §3.10，供参考。

> **`hdevelop.exe` 不在自建范围内**：不再从源码构建 IDE。HalconLite 继续自建
> `halcon/halconc/halconcpp/hdevenginecpp`（以及 `hrun/hcomp/hinfo`），开发和验收使用
> 官方 `hdevelop.exe` 通过旧名桥梁驱动这些 DLL；当前唯一测试 bin 是 `build/acceptance/bin/`。

---

## 2. 调用关系图

### 2.1 模块分层与依赖

```mermaid
graph TD
    subgraph L4["可执行程序（复现）"]
        hrun["hrun.exe"]
        hcomp["hcomp.exe"]
        hinfo["hinfo.exe"]
    end

    subgraph L4X["发行版另有，本工程不复现"]
        hbench["hbench.exe<br/>性能基准 → 用作验收驱动"]
        hcheck["hcheck_parallel.exe<br/>AOP 生成器 → 用作验收驱动"]
        hlwd["hlwd.exe<br/>联网许可看门狗 → 剔除"]
    end

    subgraph L3["脚本引擎"]
        engine["hdevenginecpp.dll<br/>1065 导出"]
    end

    subgraph L2["语言绑定"]
        cpp["halconcpp.dll<br/>14098 导出"]
        c["halconc.dll<br/>4135 导出"]
    end

    subgraph L1["核心运行时"]
        hlib["halcon.dll<br/>3353 导出"]
    end

    subgraph L0["内部静态库（无独立 DLL）"]
        lic["halcon_licensing<br/>许可/加密/主机ID"]
        com["halcon_common<br/>IO/容器/色彩转换"]
    end

    subgraph TP["三方库（静态链接进宿主）"]
        tpcore["halcon_thirdparty_core<br/>16 个核心库"]
        tpdev["halcon_thirdparty_devtools<br/>LLVM/boost/thrift/xml"]
        tptools["halcon_thirdparty_tools<br/>libxml2/libxslt/zlib"]
    end

    engine -->|"182 个函数"| cpp
    engine -->|"192 个函数"| c
    engine -->|"124 个函数"| hlib

    cpp -->|"82 个函数"| hlib
    c -->|"90 个函数"| hlib

    hlib -.->|"静态链接"| lic
    hlib -.->|"静态链接"| com
    hlib -.->|"静态链接"| tpcore

    engine -.->|"静态链接"| tpdev
    hcomp -.->|"静态链接"| tptools
    hdevelop -.->|"静态链接"| tpq

    hrun -->|"35 个函数"| engine
    hrun -->|"61 个函数"| cpp
    hrun -->|"2 个函数"| hlib

    hinfo -.->|"静态链接"| lic

    hbench -.->|"118 + 71"| c
    hcheck -.->|"17 + 7"| c

    style hlib fill:#1f4e79,color:#fff
    style c fill:#2e75b6,color:#fff
    style cpp fill:#2e75b6,color:#fff
    style engine fill:#548235,color:#fff
    style hcomp fill:#7f6000,color:#fff
    style hdevelop fill:#833c00,color:#fff
    style hbench fill:#7f7f7f,color:#fff
    style hcheck fill:#7f7f7f,color:#fff
    style hlwd fill:#7f7f7f,color:#fff
```

### 2.2 纯文本调用链（便于复制）

```
halcon.dll  (根，只依赖系统 DLL)
   ▲                         ▲
   │ 90                      │ 82
halconc.dll             halconcpp.dll
   ▲           ▲             ▲
   │118        │17           │182
   │      hcheck_parallel   │
hbench.exe                  │
                            │
                    hdevenginecpp.dll ──(192)──> halconc.dll
                            ▲
                            │ 35
                        hrun.exe ──(61)──> halconcpp.dll

hcomp.exe   ── 无 HALCON 依赖（自带 libxml2/libxslt/zlib）
hinfo.exe   ── 无 HALCON 依赖（静态链接 licensing）
hlwd.exe    ── 无 HALCON 依赖（静态链接 licensing）
hdevelop.exe── Qt5 + halconcpp(5) + halconc(776) + halcon(142)
```

---

## 3. 各模块详解

### 3.1 `halcon.dll` — 核心运行时

- **导出**：3353 个，**全部为 plain C 名**（无 MSVC 修饰）
- **导入（内部）**：无。只依赖 `kernel32/ws2_32/ole32/...` 等系统 DLL
- **被谁调用**：`halconc.dll`(90)、`halconcpp.dll`(82)、`hdevenginecpp.dll`(124)、
  `hrun.exe`(2)、`hbench.exe`(71)、`hcheck_parallel.exe`(7)、`hdevelop.exe`(142)
- **静态并入**：`halcon_licensing`、`halcon_common`、`halcon_thirdparty_core`
- **源码**：`source/hlib/` 下 30 个算法域

导出内容构成：

| 类别 | 数量 | 例子 |
|---|---:|---|
| 其他 plain C（供 halconc 转发的算子/元组符号） | 1623 | `T_*`、`F_*`、`C*` |
| `H*` 算子实现 | 1438 | `HAdaptImsize`、`HAccess`、`HAddFgClass` |
| `H*` 其他（全局量/工具） | 204 | `HDoLowError`、`HGVGet_NumOp` |
| `Hc*` C 调用框架 | 47 | `HcPreCall`、`HcCall`、`HcPostCall` |
| `CLI*` 紧凑 I/O | 20 | `CLICreateCompactInputObject` |
| 内部/修饰名 | 12 | `__autd_cm__`、`?HasCachedMinMax@...` |
| `BLOCKALLOC_INTERNAL_*` 块分配器 | 9 | `BLOCKALLOC_INTERNAL_ALLOC` |
| **合计** | **3353** | |

> **注意**：本节是 `halcon.dll` **自身**的导出表统计，它把内部符号也导出了
> （便于 `halconc.dll` 转发）。官方对外稳定 ABI 是上层的 `halconc.dll`。

### 3.2 `halconc.dll` — C 语言绑定

- **导出**：4135 个，**全部 plain C**
- **导入**：`halcon.dll` 的 **90 个**函数
- **被谁调用**：`hdevenginecpp.dll`(192)、`hbench.exe`(118)、`hcheck_parallel.exe`(17)、`hdevelop.exe`(776)
- **源码**：`source/interfaces/C/`

导出形态（三种变体）：

```c
// 类型安全版：控制参数用具体类型
threshold(const Hobject Image, Hobject *Region, double  MinGray, double  MaxGray);

// T_ 泛型版：控制参数统一为 Htuple —— IDE 动态调用用这个
T_threshold(const Hobject Image, Hobject *Region, const Htuple MinGray, const Htuple MaxGray);

// F_ 底层版：tuple 内存操作
F_destroy_tuple(...), F_set_s(...), F_set_d(...)
```

`HProto.h` 中只有 `extern "C" {`，**无任何调用约定宏** → 标准 C ABI，
任何支持 C 的语言都能调。

### 3.3 `halconcpp.dll` — C++ 语言绑定

- **导出**：14098 个，**100% MSVC 修饰名**（11430 个 `?method` + 2668 个 `??ctor`）
- **导入**：`halcon.dll` 的 **82 个**函数（**不依赖 `halconc.dll`**）
- **被谁调用**：`hdevenginecpp.dll`(182)、`hrun.exe`(61)、`hdevelop.exe`(5)
- **源码**：`source/interfaces/CPP/`

```
?AbsDiffImage@HImage@HalconCpp@@QEBA?AV12@AEBV12@AEBVHTuple@2@@Z
??0HBarCode@HalconCpp@@QEAA@AEBVHString@1@@Z
```

**ABI 约束**：导出名是 MSVC 格式，`_Z` 开头的 Itanium 风格为 0。
因此**只能被 MSVC（v140 及以后）或 clang-cl 链接**，MinGW/GCC 的 libstdc++ ABI 无法对接。

### 3.4 `hdevenginecpp.dll` — HDevelop 脚本引擎

- **导出**：1065 个，**双接口**
  - **104 个 plain C** → `HCen*` 前缀
    （`HCenCreateEngine`、`HCenExecuteProgramCall`、`HCenGetGlobalCtrlVarTuple`…）
  - **961 个 C++ 修饰名**，内部再分三类：

    | 归属 | 数量 | 内容 |
    |---|---:|---|
    | `namespace HDevEngineCpp` | **204** | 9 个类：`HDevEngine`、`HDevProgram`、`HDevProgramCall`、`HDevProcedure`、`HDevProcedureCall`、`HDevEngineException`、`HDevParseErrors`、`HDevProgramGenerator`、`HDevOperatorImplCpp` |
    | `HalconCpp`（**重导出**） | **731** | `HString`、`HTuple`、`HVector`、`HException`、`HObject` 等基础类型 |
    | 其他 | 26 | 内部辅助 |

    > **731 个重导出是刻意的**：只要链接 `hdevenginecpp.lib`，就能拿到
    > `HalconCpp` 的基础类型，客户端不必额外声明 `halconcpp` 依赖。
    > 但若直接使用 `HImage`/`HRegion` 等完整算子类，仍需显式链接 `halconcpp`。
- **导入**：`halconcpp`(182) + `halconc`(192) + `halcon`(124)
- **被谁调用**：`hrun.exe`(35)
- **源码**：`source/devtools/hengine/` + `source/devtools/hdevengine/hdevengine_cpp/`

内部子系统（从残留源码路径还原）：

| 子目录 | 文件数 | 职责 |
|---|---:|---|
| `codemodel/` | 22 | 解析树、过程体、变量、断点、JIT 过程 |
| `execution/` | 6 | 引擎主循环、JIT 代码生成、调试接口 |
| `parser/` | 3 | JIT 编译器前端 |
| `infra/` | 4 | 智能指针、内存分配、链表 |
| `operatordb/` | 3 | 算子数据库（名字→ID→签名） |
| `utilities/` | 7 | tuple 容器、Hobject 包装、XML |

**静态链接**：LLVM 10.0.0（JIT 后端）、boost 1.85、thrift 0.23、libxml2、libxslt、zlib。
全部静态化，所以 `hdevenginecpp.dll` 运行时不带第三方 DLL。

### 3.5 `hrun.exe` — 脚本执行器

- **导入**：`hdevenginecpp`(35) + `halconcpp`(61) + `halcon`(2)
- **不导入** `halconc.dll`
- **特点**：走 **C++ 接口**路线（`HDevEngine` 类 + `HalconCpp` 类）

### 3.6 `hbench.exe` — 跨机器性能基准 〔不复现，用原版作验收驱动〕

- **导入**：`halconc`(118) + `halcon`(71)
- **源码**：`source/TOOLS/hbench/`（`HBench.c`、`HBenchCInt.c`、`HBenchCORE.c`、
  `HBenchOperator.c`、`HBReference.c`、`HPrintConsole.c`）
- 为什么同时链两层：C 接口只导出部分符号，其余直接调 `halcon.dll`

自述（二进制内字符串）：

> `hbench is a benchmark tool for the HALCON machine vision library to compare`
> `the capability of various machines.`

**命令行**

```
hbench [BENCHMARKS] [RUN_MODES] [-image_size [<w> [<h>]]] [-file_aop <file>]

BENCHMARKS   -byte  -int4  -float  -region  -tuple
RUN_MODES    -sequential
             -reentrant            (默认) 重入：多实例并行，不拆算子内部
             -aop {<thread_num>}           自动算子并行化
             -parallel {<thread_num>}      各 benchmark 之间并行
其它         -reference            列出各机型的参考基准值
             -file_aop <file>      先加载 AOP 知识再做测试
             -help
```

输出形如 `HALCON 24.11 aop Benchmark (v…)`，并可与内置参考值对比。
源码文件 `HBReference.c` 即对应 `-reference` 的数据表。

**关键**：`-file_aop` 让它**消费** AOP 知识 —— 字符串明确写着
*"resets the default aop knowledge and loads an aop file prior the benchmark tests"*。

### 3.7 `hcheck_parallel.exe` — AOP 知识生成器 〔不复现，用原版作验收驱动〕

- **导入**：`halconc`(17) + `halcon`(7)
- **源码**：`source/TOOLS/hcheck_parallel/hcheck_parallel.c`（单文件）

自述（二进制内字符串）：

> `%s - determines optimized settings for HALCON's automatic operator parallelization`
> `%s checks a multiprocessor computer about its potential for speeding up HALCON`
> `operators by parallel processing.`

它是 HALCON 算子 **`optimize_aop`** 的命令行前端（导出串里可见 `T_optimize_aop`、
`write_aop_knowledge`、`set_system`）。

**命令行**

```
hcheck_parallel [-operator <name>...] [-itype <type>...]
                [-split_level <level>...] [-model threshold|linear|mlp]
                [-params] [-thread_num <n>] [-timeout <s>]
                [-file_aop <file>] [-verbose off|on|progress] [-help]

-split_level   split_domain | split_channel | split_tuple
-itype         byte int1 int2 uint2 int4 int8 direction cyclic
               vector_field complex region xld xld_cont ...
-model         threshold  固定数据量阈值（双处理器默认）
               linear     线性缩放（多处理器默认）
               mlp        MLP 神经网络，最适应但可能耗时数小时
```

**产出**：AOP 知识文件（`-file_aop`）。之后在程序里用
`read_aop_knowledge` 显式加载，或让 `hbench -file_aop` 使用。

---

#### AOP 是什么，为什么需要这两个工具

**AOP = Automatic Operator Parallelization**。HALCON 能把单个算子内部按
`split_domain`（域）/ `split_channel`（通道）/ `split_tuple`（元组）拆到多线程。

问题是**最优线程数取决于硬件拓扑与数据规模**：小图上开 8 线程反而更慢。
所以需要一个"知识库"告诉运行时每个算子该用几线程 —— 这正是：

```
hcheck_parallel.exe   ──测量并生成──>  *.aop 知识文件
                                          │
                     read_aop_knowledge ──┤（程序内显式加载）
                     hbench -file_aop ────┘（基准测试时加载）
```

两者关系一句话：**`hcheck_parallel` 产出 AOP 知识，`hbench` 消费它做跨机型对比。**

#### 对复现工程的含义

| 事实 | 影响 |
|---|---|
| `hcheck_parallel` 只导入 17 个 C 函数 | 它几乎是单算子封装 —— 工作量小，但**依赖 `optimize_aop` 实现正确** |
| `hbench` 导入 118 + 71 个函数 | 它要真跑各类算子，**必须等 P4 大部分算子上线** |
| `optimize_aop` / `read_aop_knowledge` 属 `system` 域 | 两者都要等 P4.1 完成 |
| AOP 知识有 `threshold`/`linear`/`mlp` 三种模型 | `mlp` 暗示 HALCON 内部用感知机预测线程数，属高复杂度点 |

因此这两个工具在计划里属 **P6**，且 `hbench` 应排在 P4 之后；`hcheck_parallel`
可以在 P4.1（`system` 域）完成时先行验证。

### 3.8 `hcomp.exe` — 扩展包编译器（兼代码生成器与 XSLT 处理器）

- **导出**：251 个（**全是 libxslt 的符号**，被静态链进来后一并导出）
- **导入（内部）**：**无**
- **静态并入**：`halcon_common` + `halcon_thirdparty_tools`（libxml2/libxslt/zlib）
- **源码**：`source/TOOLS/hcomp/`
- **独立性**：完全不依赖 `halcon.dll` —— 它只做**源码生成**，不需要运行时

**两种工作模式**（实测字符串）：

```
Usage: hcomp -(H|C|P|X|N|Y|M|Rxxx|T) -u [-p<package>] <options> <def-files>
Usage: hcomp -T {-p <name> <value>} <xsl-file> [<xml-file>]
```

| 模式 | 作用 |
|---|---|
| `-H` / `-C` | 生成 **HALCON/C** 扩展包骨架 |
| `-P` | 生成 **C++** 接口 |
| `-N` | 生成 **.NET Framework** 接口 |
| `-T` | **XSLT 处理器** —— 这就是它链接 libxml2 + libxslt 的原因 |

内置代码生成模板在字符串里可见：

```
* Usage: Interface to C
* Usage: Interface to C++
* Usage: Interface to Microsoft .NET Framework
# Usage: Interface to Python
```

示例（二进制内置）：

```
Example 1: hcomp -H -u -pmylib myprocs.def  Creates package 'mylib'
Example 2: hcomp -P -u -pmylib myprocs.def  Creates C++ interface for 'mylib'
```

它解析 `.def` 里的算子声明（含 `<example>`、`<translation lang="en_US">` 等文档节点），
输出可编译的扩展包源码与头文件。

### 3.9 `hinfo.exe` — 许可与环境诊断

- **导入**：无内部依赖，静态并入 `halcon_licensing`
- **命令行**：`-V` / `--version` 只打印版本

**输出分四块**（实测字符串）：

```
*** License Information ***
   License file:  /  License type:  /  License valid until:
   Licensed version:  /  Licensed hostid:  /  Licensed modules:
   License is OK

*** Diagnosing license issues ***
   Found the following license files:  /  No license files where found.
   Try licenses in ...

*** Environment Variables ***
   HALCONROOT  HALCONARCH  HALCONEXAMPLES  HALCONIMAGES
   HALCONEXTENSIONS  HALCON_NO_OPENGL  HALCON_LICENSE_FILE

*** Host IDs ***
```

还报告 `HALCON version` / `HALCON edition` / `Operating system version` /
`CUDA Version` / `cuDNN Version` / `cuBLAS Version`。

许可判定走 **CodeMeter（Wibu）**：可见 `CmGetVersion`、`CmPluginReadLicense`，
以及 *"Function 'CmGetVersion' not found in 'CodeMeter Runtime library'"*。

### 3.10 `hlwd.exe` — 许可看门狗（会联网） 〔不复现，已剔除〕

- **导入**：**只有 `KERNEL32.dll` 的 94 个函数**，其余全靠 `LoadLibrary` 动态解析
- **自我描述**（UTF-16 字符串）：**`HALCON License Watchdog`**
- 体积仅 267 KB

**关键特征**

| 证据 | 含义 |
|---|---|
| `Function 'curl_easy_init' not found in 'libcurl'` 等 12 条 | **运行时动态加载 `libcurl.dll`** |
| `Content-Type: application/json` | 发 **HTTP/JSON 请求** |
| `CreateMutexA` / `ReleaseMutex` | 单实例保护 |
| `TerminateProcess` | 能终止其他进程 |
| 无 `CreateService` / `RegOpenKey` | **不是 Windows 服务**，不写注册表 |
| 无 `halcon.dll` / `halconc.dll` 导入 | 完全独立于运行时 |
| **无 `.spdx.json` 文档** | 全 `bin/` 只有它缺 SPDX —— 说明不含任何第三方库 |
| 仅 267 KB（对比 `hinfo.exe` 1.37 MB） | 装不下 licensing 栈（liblicense+hcrypto+BigDigits+TweetNaCl） |
| 零 `MVTec Licensing` / `liblicense` / `WibuCm` / `CodeMeter` 特征串 | **不静态链接 `halcon_licensing`** |

> **未确定**：它访问的服务器地址与具体协议未在明文串中出现
> （查到的所有 URL 均为 Authenticode 签名证书链的 OCSP/CRL 地址，
> 属于签名残留，不是它的目标端点）。可能为运行时拼装或加密存储。

**结论**：这是个**联网的许可校验组件**，与 MVTec 的远程服务绑定。

### 3.11 `hdevelop.exe` — IDE（默认 `OFF`）

- **导入**：`halconcpp`(5) + `halconc`(776) + `halcon`(142)
  + Qt5 全套（`Qt5CoreMVTec` 1083、`Qt5WidgetsMVTec` 2267、`Qt5GuiMVTec` 585…）
  + `ruiSDK_5.6.0.x64.dll`(13) + `mvloglib.dll`(11)
- **主接口是 C**，C++ 只做窗口桥接

那 5 个 C++ 函数全是桥接：

```
??0HWindow@HalconCpp@@    HWindow 构造
??1HWindow@HalconCpp@@    HWindow 析构
??1HTuple@HalconCpp@@     HTuple 析构
?GetHctupleRef@HTuple@HalconCpp@@   ← 取出底层 Hctuple 指针，喂给 C 接口
?QueryColor@HWindow@HalconCpp@@     查询窗口颜色
```

776 个 C 接口的构成：

| 形态 | 数量 | 说明 |
|---|---:|---|
| `T_*` 泛型版 | 564 | 控制参数全 `Htuple`，适合动态派发 |
| 无前缀 | 193 | 类型安全版 |
| `F_*` | 19 | tuple 底层 |

142 个 `halcon.dll` 直接导入是 **IDE 特有的自省能力**：

| 前缀 | 数量 | 用途 |
|---|---:|---|
| 其他（算子/元组符号直连） | 103 | 绕过 C 层的直接调用 |
| `HpThread*` | **22** | 线程、读写锁、条件变量、睡眠事件 |
| `HX*` | 6 | 内存重分配 |
| `HOIGet*` | 4 | 算子参数个数查询（`HOIGet_NumInpObjPar`…） |
| `HTranscodeUtf*` | 3 | UTF-8 与系统编码互转 |
| `HGVGet*` | 3 | 算子总数、界面语言 |
| `HPHGet*` | 1 | 堆峰值查询 |
| **合计** | **142** | |

对照 `hrun.exe` 的 **C++ 路线**，两者形成互补：

| | `hdevelop.exe` | `hrun.exe` |
|---|---|---|
| `halconc.dll` | **776** | 0 |
| `halconcpp.dll` | 5 | 61 |
| `hdevenginecpp.dll` | 0 | 35 |
| `halcon.dll` | 142 | 2 |

原因：IDE 要按名字/ID 动态调算子、要枚举参数生成面板；
执行器的调用序列在编译期已固定，用 C++ 类更直接。

#### `hdevelop.exe` 的处理

`hdevelop.exe` **不属于 HalconLite 的自建产物**。本工程不再保留 IDE 源码、
Qt 专用 vcpkg overlay/triplet、`vs2019-x64-hdevelop` preset 或 `release-hdevelop`
构建入口。

开发和验收路线固定为：官方 `hdevelop.exe` + HalconLite 运行时。当前由
`tools/deploy_renamed_runtime.ps1 -Mode HDevelopBridge` 生成
`build/acceptance/bin/`，其中官方宿主文件来自
`C:\Program Files\MVTec\HALCON-24.11-Progress-Steady\bin\x64-win64`，
`halcon*.dll` 桥梁转发到 HalconLite 的 `lite*.dll`。

---

## 4. 静态内部库（不产生 DLL）

| 目标 | 源码 | 并入 | 说明 |
|---|---|---|---|
| `halcon_common` | `source/common/` | `halcon.dll`、`hcomp.exe` | IO 辅助、容器、色彩转换 |
| `halcon_licensing` | `source/licensing/` | `halcon.dll`、`hinfo.exe`、`hlwd.exe` | 许可、加密、主机 ID |

两者都带 `INTERNAL` 标记，**不参与 `install`** —— 与发行版 `lib/` 只有导入库一致。

---

## 5. 三方库归属

| 聚合目标 | 库 | 宿主 |
|---|---|---|
| `halcon_thirdparty_core` | zlib、libpng、tiff、libjpeg-turbo、jasper、pcre2、qhull、lapack、fftw3、opencascade、curl、openssl、mimalloc、cjson、protobuf、onednn、onnx | `halcon.dll` |
| `halcon_thirdparty_devtools` | ↑ core + LLVM、thrift、libxml2、libxslt、boost | `hdevenginecpp.dll` |
| `halcon_thirdparty_tools` | zlib、libxml2、libxslt | `hcomp.exe` |

因为全部静态链接，**运行时零第三方 DLL 依赖** —— 与发行版一致。

---

## 6. 调用机制

### 6.1 编译期：隐式链接（import library）

所有模块间调用都是**隐式链接**：CMake 的 `target_link_libraries` 生成
`.lib` 导入库，链接器把 DLL 名和函数名写进 PE 导入表。

```
halconcpp.lib  →  halconcpp.dll  →  PE 导入表记录 "halcon.dll!T_xxx"
```

### 6.2 运行时：只有一条动态加载路径（原版另有两条，本工程不含）

本工程内**没有任何 `LoadLibrary`**。所有 DLL 由 Windows 加载器按导入表自动拉起。

> **原版 `halcon.dll` 会动态加载两个模块，本工程不复现**：
>
> | 被加载 | 触发条件 | 状态 |
> |---|---|---|
> | `halcondl.dll` | 首次调用深度学习算子 | ❌ 已剔除（XPI 插件） |
> | `hcanvas.dll` | 首次使用图形绘制 | ❌ 已剔除（XPI 插件） |
>
> 证据：`halcon.dll` 内残留错误消息
> `"DL: The DL module (libhalcondl.so/halcondl.dll) could not be loaded"`，
> 以及 `"halcondl"` 字符串 1058 处、`"hcanvas"` 33 处。
> 剔除后，DL 算子与 `hcanvas` 绘制在运行时不可用。

### 6.3 XL 变体的处理

本工程**不构建 XL**。`HC_LARGE_IMAGES` 宏未被任何目标定义，因此走
`include/IPType.h` 的默认分支（`HIMGCOOR=int16_t`、`HIMGDIM=int32_t`），
与发行版 **std 版**一致。

---

## 7. 构建产物对照

```
build/<preset>/out/
├── bin/          halcon.dll  halconc.dll  halconcpp.dll  hdevenginecpp.dll   ┐
│                 hrun.exe  hcomp.exe  hinfo.exe                             ├ 复现 6 个
└── lib/          halcon.lib  halconc.lib  halconcpp.lib  hdevenginecpp.lib
```

`install` 后：`bin/` 放 DLL 与 EXE，`lib/` 放 4 个导入库，`include/` 放 158 个头文件。
内部静态库 `halcon_common`/`halcon_licensing` **不会**出现在 `lib/`。

hbench / hcheck_parallel / hlwd **不在产物中** —— 用发行版原件（详见 §1）。

---


## 8. 一句话记忆

```
halcon.dll          算法核心，纯 C，零依赖，被所有人调用
 ├─ halconc.dll      C 绑定（对外主 ABI，最稳定）
 ├─ halconcpp.dll    C++ 类封装（MSVC ABI 限定）
 └─ hdevenginecpp.dll 脚本引擎（同时提供 C++ 与 C 两套接口）
      └─ hrun.exe    执行器（C++ 路线）

halconc.dll ──> hdevelop.exe（C 路线，776 个 C 函数 + 5 个 C++ 桥接）

hcomp.exe ── 扩展包编译器，独立于运行时（只需 libxml2/libxslt）
hinfo.exe ── 许可与环境诊断，静态链 licensing

hdevelop.exe ── 条件产物，需 Qt5（默认 OFF）

── 以下用发行版原件，不重写 ──
hbench.exe / hcheck_parallel.exe   验收驱动（拿原版跑我们的 DLL）
hlwd.exe                          联网许可看门狗，剔除
```
