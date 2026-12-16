# 扩展包算子移植 — 部署与运维说明

## 部署清单（runtime 目录，与 lite*.dll 同放）

扩展算子给 litecore/litecapi 引入的动态依赖（全部可从扩展包
`build/vcpkg_installed/x64-windows/bin` 或本项目 `vcpkg_installed/x64-windows/bin` 取得）：

| DLL | 用途 | 何时必须 |
|---|---|---|
| muparser.dll | cv_lm/cv_linear 表达式解析 | 用到拟合算子时（当前非 delay-load，始终随 litecore 加载） |
| opencv_core451.dll / opencv_imgproc451.dll / opencv_imgcodecs451.dll | OpenCV 算子核心 | 同上 |
| opencv_features2d451.dll / opencv_calib3d451.dll / opencv_flann451.dll | 特征/匹配/估计 | cv_orb/sift/akaze/bf_knn/estimate_* 时 |
| opencv_imgcodecs 的编解码依赖（libpng16/libjpeg-turbo/libtiff/libwebp/zlib） | cv_write_image/remap 编解码 | 读写对应格式时 |
| openvino.dll + openvino_intel_cpu_plugin.dll + openvino_ir_frontend.dll（+ auto/auto_batch 插件按需） | semseg/yolo 推理 | 仅推理算子；GPU/NPU 再加对应插件 |
| nvinfer*.dll（NVIDIA SDK） | semseg_trt_* | 仅 TensorRT 算子；缺席报 31010，不影响其他 |

配置入口：CMake 变量 `HALCON_EXTPKG_ROOT` 指向扩展包根（提供 OpenCV/OpenVINO 的
lib/include）；不设置则整组扩展算子在编译期缺省（当前默认引用扩展包路径）。

## 已知限制（移植过程发现，记录在案）

1. **扩展包参考侧自身缺陷**：其 `help/operators_en_US.num` 与 DLL 注册表不一致
   （DLL 11-21 新于 help 10-24），部分较新算子（cv_gaussian_kernel 家族、cv_mat_mul、
   ROI 族等）在官方 hrun/HDevelop 下校验不过（invalid line）。已用其自身构建强制
   重生成 help 并同步包目录（修复大部分）。使用时若遇"invalid program line"，
   先重建扩展包 help 目标再试。
2. **我方引擎暂不支持冒号分段调用语法** `(in_obj : out_obj : in_ctrl : out_ctrl)`：
   参数按逗号切分后与签名个数不符会被静默跳过；请使用平铺写法（所有对象参数在前、
   控制参数在后，与签名顺序一致）。修复纳入后续引擎迭代。
3. **原生 min_max_gray 对 uint2 图像读数有误**（值域被读成 0..255）：原生算子既有
   问题，与本次移植无关；逐像素 get_grayval 读数正确。另案修复。
4. write_image_exif 为桩（exiv2 无法在本机构建），调用返回 30053。
5. cv_multi_frame_median 需要多通道 iconic 输入，当前构建 channels_to_image 等
   多通道构造算子未实现，暂无法端到端验证。
6. TensorRT 后端（semseg_trt_load_model/predict）为运行时探测桩：无 NVIDIA SDK 报
   31010；有 SDK 但未移植 TRT 后端报 31011。

## 验收基线

Math 12 算子、OpenCV 61 算子已逐组与官方运行时+扩展包做对照验证（残差/RSS 在 1e-15 噪声级）；
OpenVINO 错误路径已验证，真值对照需使用者提供自有 IR 模型文件。
