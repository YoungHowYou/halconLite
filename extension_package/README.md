# VisionExt — 自建扩展包（部署名不含 halcon）

把 Halcon_SoftwarePackage 的 Math / OpenCV / OpenVino / TensorRT 四模块
（87 个算子，def 来自原仓库；2026-12-16 同步新增 `arma_makima_interp1`、
`roi_grid_contrast`、`cv_dft`、`cv_split`、`cv_merge`、`cv_min_max_loc`、
`cv_erode`、`cv_dilate` 共 8 个算子）打包成标准 HALCON 扩展包机制下的
`VisionExt.dll`，跑在自建运行时（HalconLite）上——直接链接 `litecore.lib`，
不使用任何 `halcon*.dll` 桥接层。

## 构建

```bat
cmake -S extension_package -B build/extpkg-build -G "Visual Studio 16 2019" -A x64
cmake --build build/extpkg-build --config Release
rem 产物: build/extpkg-build/bin/Release/VisionExt.dll
```

依赖（首次需要）：
- HalconLite 已构建（`cmake --build --preset release`）——提供 litecore.lib
  与 include/；
- 原扩展包 vcpkg 目录（CMake 里 `EXT_VCPKG`，默认指到
  `../Halcon_Extension/Halcon_SoftwarePackage/build/vcpkg_installed/x64-windows`）
  提供 OpenCV / muparser / openvino 的 import lib 与头文件。

运行时依赖 DLL 与包同目录放置：opencv_core/imgproc/imgcodecs/features2d/
calib3d/flann(+4 后缀变体)、muparser.dll；openvino.dll 为 delay-load，
仅在调用推理算子时才需要。

## 使用（无需环境变量）

把包目录放到宿主 exe 同级（目录名 = DLL 基名）：

```
bin\literun.exe
bin\VisionExt\VisionExt.dll      <- 运行时自动发现
bin\VisionExt\opencv_*.dll, muparser.dll
```

运行时按约定相对路径自发现，宿主 exe 目录与 litecore 目录都会被扫描：
- `<base>\<名>\<名>.dll`（如 bin\VisionExt\VisionExt.dll）
- `<base>\extensions\<名>\<名>.dll`
- `<base>\<基名>.dll`（目录自身即包）

候选 DLL 必须导出 HXPkgInit 才会注册；探测过程静默。

HDevelop 场景：帮助门校验 `<exe>\help\operators_en_US.num` 行数 ==
HGVGet_NumSysOp()（2312 + 包内算子数 87 = 2399），场地 help 由
`tools/gen_help_num.py` 生成；help_dir 解析优先 `<exe>\help`
（运行时内建，见 source/hlib/system/sysops.c）。

## 目录结构

- `def/` — 四个模块的算子定义（拷自原仓库，未改）。`<-` 后有空格与否
  两种写法都有，解析时注意。
- `source/` — 移植的算子实现，按官方包布局组织：每模块一个
  `Halcon_<Module>.cpp`（Math/OpenCV/OpenVino/TensorRT），加 cvflow/seg/yolo
  子工程与 hdict_core/json.hpp。四个 Halcon_*.cpp 最初由 `make_supply.py` 从
  git 历史（cd4d6aa1 / d08249ab / 75457a8c）的原始移植代码生成，后续新增
  算子直接维护在模块 cpp 的手写追加区（**不要再跑 `make_supply.py` 覆盖**）。
- `source/VisionExt.c` + `include/VisionExt.h` — `gen_forwards.py` 生成的
  C<physical>→H<impl> 转发层（87 个），即官方 Halcon_<Package>.c/.h 角色。
  命名规则：physical 以 CH 开头则去掉 C 加 H
  （CHcv_lm_fit→Hcv_lm_fit），否则直接加 H（Ccv_threshold→HCcv_threshold）。
- `build/HVisionExt.c` — 我们的 hcomp.exe 生成的包初始化代码
  （`hcomp -H -u -pVisionExt def\*.def`）。
- `make_supply.py` / `gen_forwards.py` — 可重复生成脚本，Halcon_*.cpp /
  VisionExt.c / .h **不要手改**，改脚本后重跑。

## 新增算子流程

1. **def 加定义**：在对应模块的 def 文件（或新建 def）加算子段：
   `算子名<- C物理名[入对象:出对象:入控制:出控制]` + parameter 描述块。
2. **写实现**：在 source/ 对应模块的 `Halcon_<Module>.cpp` 加函数（模块内
   纯手写、非生成区的部分），命名规则 physical→impl：
   `CH` 开头去掉 C 加 H（`CHcv_lm_fit`→`Hcv_lm_fit`），否则直接加 H
   （`Ccv_threshold`→`HCcv_threshold`）。签名
   `extern "C" Herror H名字(Hproc_handle ph)`，返回 H_MSG_OK 或错误码。
   参数读写走官方 HLI（HGetSPar/HGetPElemD/HGetObj/HGetDImage 读；
   HCrObj+HPutDImage+HPutRect 出图像、HPPutElem 出 ctrl、
   HXAllocOutputHandle 出句柄）；dict 参数参考 source/Halcon_OpenVino.cpp 的
   HtsExtInDict + 镜像层。文件 UTF-8、函数 extern "C"。
   实现层如需 litecore 内部助手，确认其头文件已 HLibExport（没有就加上，
   桥接自动生成转发）。
3. **一键重建**：`extension_package
ebuild.bat`
   （gen_forwards → hcomp 重生成 HVisionExt.c → 编译 → 部署场地 →
   重建 help .num 门）。**算子数量变化后这步必做**（2391 行门）。
4. **验收**：在 tests/ext_acceptance/ 加 ac_*.hdev，
   `bash tests/ext_acceptance/compare_venue.sh` 与官方对拍；
   纯新算子（官方没有）写断言式 hdev 放场地 examples/extension_package/。

不需要动：litecore 装载器（extpkg.c 全自动注册 arity/签名/类型码）、
hli/hlibenv（arity 覆盖自动生效）、opdispatch（参数名/类型/info
合成自动生效）。

## 与官方包的关系

- 接口名 1:1（cv_* / std_* / eigen_* / arma_* / semseg_* / yolo_* /
  OpenvinoLoadModel / remap / write_image_exif / CLAHE_image / PNGIn/Out …），
  def 未动，HDevelop 脚本零修改。
- 不复刻的部分：CVRegion（放弃，走原生算子逆向）、Sqlite/Modbus/Mysql/
  Ransac/Spdlog/ParmUI/Dict（后续再说，def 未拷入）。
- 算子实现层引用的是官方 HLI（HGetSPar/HGetDImage/HCrObj/HPPutElem…），
  外加少量从 litecore 导出的内部助手（HtsRegionAlloc/HtsOutLongs/
  g_dict_type 等 20 个，头文件已加 HLibExport，桥接对 data 走兼容槽）。
