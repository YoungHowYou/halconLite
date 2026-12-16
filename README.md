# HalconLite

一个与 **HALCON 24.11（x64 Windows）接口兼容**的自建机器视觉运行时与 **C++ HDevEngine 宿主实践**项目。

本项目重点展示两件事：
1. **C++ 与 HDevelop 脚本引擎对接**：在 C++ 应用中通过 `HDevEngineCpp` 加载并执行 `.hdev` 过程，完成 `cv::Mat` / JSON 与 HALCON 对象、字典之间的数据交换，并妥善处理引擎生命周期、资源所有权与多线程安全。
2. **部分 HALCON 高级视觉能力的兼容实现**：包括 2D DataCode（ECC200）检测与定位、形状匹配、XLD 轮廓处理、常用图像/区域/元组算子，以及基于 OpenCV / OpenVINO 的 `VisionExt` 扩展包算子。

---

## 合规与版权声明（重要）

> **用途限制：本项目仅供个人学习与研究人员学习 HALCON 的算法原理、接口设计与软件架构之用，严禁任何商业用途！**
> 任何将本项目全部或部分代码用于商业产品、工业产线检测、付费服务、对外销售或其他营利活动的行为，均不在授权范围内。

- **非商业许可**：本项目自研代码采用 [PolyForm Noncommercial License 1.0.0](LICENSE) 发布，仅允许非商业的学习、研究、实验与个人项目使用。
- **不含官方组件**：本仓库不包含任何 MVTec HALCON 官方二进制（DLL/EXE）、导入库（LIB）、SDK 头文件或官方文档。
- **头文件自备**：仓库中的 `include/` 目录已被 Git 忽略。构建前请通过脚本或手动方式，从**您本机合法安装并持有授权的 HALCON 24.11** 中复制头文件（详见[快速开始](#1-补齐官方头文件)）。
- **不绕过授权**：本项目不提供、不绕过任何商业授权或许可证机制，亦与 MVTec Software GmbH 无任何隶属或背书关系。
- **商标归属**：`HALCON`、`HDevelop`、`HDevEngine` 及相关标识均为 **MVTec Software GmbH** 的商标或注册商标，其权利归原厂商所有。使用官方 `hdevelop.exe` / `hrun.exe` 请遵守 MVTec 最终用户许可协议（EULA）。

---

## 核心能力一览

### 1. C++ HDevEngine 宿主对接（`integrations/`、`tests/cpp/`）
- **标准 C++ 调用链**：`HDevEngine` → `LoadProgram` → `HDevProcedure` → `CreateCall` → `SetInputCtrlParamTuple` / `SetInputIconicParamObject` → `Execute` → 读取输出参数。
- **资源与内存安全**：
  - `InitCallKeeper` 模式：将 `HDevProcedureCall` 及引擎句柄挂载到资源字典（`ResourceDict`），防止反复 `Detection_init` 造成句柄与内存泄漏。
  - 多线程宿主通过互斥锁串行化对共享 `HDevProgram` 的调用，避免并发执行崩溃。
- **OpenCV 数据桥接**（见 [MlDefectDetection.cpp](integrations/MLDefectDetection/src/MlDefectDetection.cpp)）：
  - `cv::Mat` ↔ `HObject`（单通道 `GenImage1`、三通道 `GenImage3`、通道分离与合并）。
  - JSON ↔ `HDict` 递归转换；支持 UTF-8 中文路径读图。

### 2. 同一套 C++ 代码，双运行库对照
`tests/cpp/el_engine.cpp` 实现了完整的 `Detection_init` / `Detection_process` 调用流程，既可以通过 [build_el_engine.bat](tests/cpp/build_el_engine.bat) 链接**自建运行时**（`litecore` / `litecpp` / `litedevengine`），也可以通过 [build_el_engine_official.bat](tests/cpp/build_el_engine_official.bat) 链接**官方 HALCON SDK**，便于逐变量比对行为差异。

### 3. 高级功能算法复现与扩展包（`source/`、`extension_package/`）
- **自建运行时**：`litecore.dll`（核心算子）、`litecapi.dll`（C 接口）、`litecpp.dll`（C++ 接口）、`litedevengine.dll`（HDevelop 解释器与 C++ 引擎），以及兼容官方扩展包加载机制的 `halcon*.dll` 转发桥接层。
- **算法覆盖**：ECC200 DataCode 检测/定位/精修、形状模型匹配（`create_shape_model` / `find_shape_model`）、XLD 轮廓几何运算、阈值/形态学/测量等。
- **VisionExt 扩展包**（[extension_package/](extension_package/README.md)）：封装 OpenCV 几何拟合、RANSAC、特征匹配及 OpenVINO YOLO 语义分割/缺陷检测算子（如 `cv_*`、`yolo_seg_detect`），可直接在 `.hdev` 中调用。

---

## 环境要求

- Windows 10/11 x64
- Visual Studio 2019（MSVC v142）或更高版本
- CMake ≥ 3.25，Python 3（用于生成导出定义 `.def`）
- 本机已安装 **HALCON 24.11**（仅需其 SDK 头文件；若需运行官方 `hdevelop.exe` 或使用官方库做 A/B 对照，需有效授权）

---

## 快速开始

### 1. 补齐官方头文件

仓库不携带 MVTec 头文件。请运行同步脚本，从本机 HALCON 安装目录复制到 `include/`（脚本默认读取环境变量 `HALCONROOT`）：

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File tools\sync_headers.ps1

# 如果未设置 HALCONROOT，可显式指定安装路径：
powershell -NoProfile -ExecutionPolicy Bypass -File tools\sync_headers.ps1 -HalconRoot "C:\Program Files\MVTec\HALCON-24.11-Progress-Steady"
```

也可以手动将 `%HALCONROOT%\include\` 下的全部内容复制到仓库根目录的 `include\` 中（无需修改任何官方头文件）。

### 2. 构建自建运行时

```powershell
cmake --preset vs2019-x64
cmake --build --preset release
```

构建产物位于 `build/vs2019-x64/out/bin/Release/`：
- 运行时：`litecore.dll`、`litecapi.dll`、`litecpp.dll`、`litedevengine.dll`
- 桥接层：`halcon.dll`、`halconc.dll`、`halconcpp.dll`、`hdevenginecpp.dll`（用于兼容按官方名称链接的扩展包，部署时应与宿主 exe 放在同一目录）
- 命令行工具：`literun.exe`（脚本执行器）、`hcomp.exe`（扩展包编译器）、`hinfo.exe`

> 默认预设不启用第三方图像编解码库（PNG/JPEG/TIFF）。如需这些格式支持，可安装 vcpkg 依赖后使用 `vs2019-x64-vcpkg` 预设构建。

### 3. 运行 C++ HDevEngine 端到端测试

无需外部模型或图片，直接验证 C++ 引擎加载 `.hdev`、执行过程、字典与元组读写：

```bat
call "C:\Program Files (x86)\Microsoft Visual Studio\2019\Community\VC\Auxiliary\Build\vcvars64.bat"
set BIN=%CD%\build\vs2019-x64\out\bin\Release
set LIB=%CD%\build\vs2019-x64\out\lib\Release

cl /nologo /EHsc /MT /O2 /std:c++17 /I "%CD%\include" ^
   tests\cpp\hdevengine_check.cpp ^
   "%LIB%\litedevengine.lib" "%LIB%\litecpp.lib" "%LIB%\litecapi.lib" "%LIB%\litecore.lib" ^
   /Fe:"%BIN%\hdevengine_check.exe" /link /SUBSYSTEM:CONSOLE

"%BIN%\hdevengine_check.exe"
```

预期输出：`hdevengine_check: all checks passed`

也可以直接用脚本执行器运行 `.hdev`：

```bat
build\vs2019-x64\out\bin\Release\literun.exe tests\hdev\smoke.hdev
```

### 4. 完整工业检测集成示例

- [integrations/MLDefectDetection/](integrations/MLDefectDetection/src/MlDefectDetection.cpp)：背光划痕缺陷检测 C++ DLL，演示 `EngineHost` 单例、互斥串行、`InitCallKeeper` 防泄漏、`cv::Mat` 转换及 `VisionExt` 扩展包调用。
- [integrations/ELTiming/](integrations/ELTiming/README.md)：独立的 `Detection_process` 耗时压测控制台程序，可一键部署到无 HALCON 环境的机器上运行。

---

## 如何使用官方 hdevelop.exe 运行 .hdev

如果您想在官方 HDevelop IDE 中运行或调试本仓库的 `.hdev` 脚本（例如 [integrations/MLDefectDetection/hdev/EL.hdev](integrations/MLDefectDetection/hdev/EL.hdev)）：

1. **启动 HDevelop**：从开始菜单或安装目录（如 `C:\Program Files\MVTec\HALCON-24.11-Progress-Steady\bin\x64-win64\hdevelop.exe`）启动。
2. **打开脚本**：`文件 → 打开`，选择对应的 `.hdev` 文件，按 `F5` 运行或 `F6` 单步执行。
3. **注意相对路径**：`.hdev` 中的相对路径（如 `./config/...`、`./images/...`）相对于 **HDevelop 进程的当前工作目录**。建议在脚本中使用绝对路径，或先在 `main` 中通过 `set_system` / 路径拼接确保资源可被找到。测试图片与 OpenVINO 模型文件需自行准备（模型路径由 `ParmDict` 中的 `Model.Path` 指定）。
4. **如果脚本使用了扩展包算子**（如 `cv_lm`、`yolo_seg_detect`）：
   - 先按 [extension_package/README.md](extension_package/README.md) 构建出 `VisionExt` 扩展包目录（内含 `VisionExt.dll`、算子定义及 help）。
   - 设置系统环境变量 `HALCONEXTENSIONS` 指向该扩展包目录，然后**重启 HDevelop**。
   - 确保扩展包依赖的 `opencv_*.dll`、`muparser.dll`、`openvino*.dll` 等位于扩展包目录或系统 `PATH` 中。
5. **命令行无界面运行**：若脚本不含窗口交互，也可在命令行使用官方 `hrun.exe` 执行：
   ```bat
   set HALCONEXTENSIONS=<你的扩展包目录>
   "%HALCONROOT%\bin\x64-win64\hrun.exe" path\to\script.hdev
   ```

---

## 目录结构

| 路径 | 说明 |
|---|---|
| `source/hlib/` | 核心运行时（图像、区域、XLD、匹配、ECC200、字典、元组、宿主层等） |
| `source/interfaces/` | C（`litecapi`）与 C++（`litecpp`）接口绑定 |
| `source/devtools/` | HDevelop 解释器（`hengine`）与 C++ 引擎绑定（`hdevengine`） |
| `source/TOOLS/` | `literun`、`hcomp`、`hinfo` 命令行工具 |
| `integrations/` | C++ HDevEngine 业务集成与性能压测示例 |
| `tests/cpp/`、`tests/hdev/` | C++ 引擎测试、双栈对照构建脚本及 `.hdev` 测试脚本 |
| `extension_package/` | `VisionExt` 扩展包源码（OpenCV / OpenVINO / Math） |
| `baseline/` | 接口导出符号与算子签名基线（用于生成链接 `.def` 与兼容性核对） |
| `docs/` | [模块架构说明](docs/ARCHITECTURE.md)、[扩展包移植说明](docs/EXTENSION_PORT.md) |
| `tools/sync_headers.ps1` | 从本机合法 HALCON 安装同步头文件的辅助脚本 |

## 已知限制

- 本项目并非对 HALCON 全部数千个算子的完整替代，未实现的算子会返回未实现错误或空结果，请以实际测试为准。
- 仅支持 Windows x64；不包含深度学习训练框架与云端授权模块。
- 自建解释器暂不支持 HDevelop 的冒号分段参数语法 `(in : out : in_ctrl : out_ctrl)`，请使用平铺参数写法。

## License

本项目自研源码采用 **[PolyForm Noncommercial License 1.0.0](LICENSE)** 发布：
- ✅ 允许：个人学习、算法研究、实验测试、业余项目、非营利教育机构使用，以及保留版权声明前提下的非商业修改与分发。
- ❌ 禁止：**任何商业用途**（包括但不限于商业产品集成、工业现场部署、付费技术服务、销售等）。

> 注：由于明确禁止商业使用，本许可属于“源码可见（Source-Available）非商业许可”，不属于 OSI 定义的开源许可证。第三方组件（如 `nlohmann/json` 采用 MIT，OpenCV、OpenVINO、libpng 等可选依赖）仍遵循其各自的开源许可证，不受本非商业条款限制。
