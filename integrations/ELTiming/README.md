# ELTiming — Detection_process 耗时测试（C++ HDevEngine，控制台）

用 **C++ HDevEngine**（`HDevEngineCpp`）加载 `EL.hdev`，先调 `Detection_init`，再循环调
`Detection_process`，打印每轮耗时和 min/avg/median/max。只链接自建运行时
（`litecpp / litedevengine / litecore`），**不链接任何 HALCON 产品 DLL**，也不需要 OpenCV。

计时口径：只包住 `Detection_process` 的 `Execute()`；读图、拼图、`Detection_init` 不计入。

## 1. 构建

```powershell
# 运行时先有一份 Release 构建（produces build/vs2019-x64/out/bin/Release/lite*.dll）
cmake --preset vs2019-x64
cmake --build --preset release

# 本程序
cmake -S integrations/ELTiming -B build/eltiming -G "Visual Studio 16 2019" -A x64
cmake --build build/eltiming --config Release
```

产物：

| 路径 | 说明 |
|---|---|
| `build/eltiming/bin/Release/ELTiming.exe` | 只读程序本体 |
| `build/eltiming/deploy/` | **自包含目录**（约 400 MB），整个拷到新电脑即可运行 |

`deploy/` 里有：`ELTiming.exe`、四个 `lite*.dll`、VC142 运行库（app-local）、
`hdev/EL.hdev`、`config/AlgConfig/semseg_576_int8.{xml,bin}`、`VisionExt/`（扩展包 +
OpenVINO/OpenCV/TBB 那一整套）。脚本/模型来源目录可用
`-DEL_TIMING_SOURCE_DIR=<dir>` 指定（默认指向 `integrations/MLDefectDetection`）。

## 2. 部署到新电脑

1. 整个 `deploy/` 目录拷过去（路径随意，含中文也行；实测中文路径读图正常）。
2. 直接运行 `ELTiming.exe`：脚本、模型、测试图都是**相对路径**，全部按 exe 所在目录解析
   （`hdev/EL.hdev`、`config/AlgConfig/semseg_576_int8.xml`、`images/1,2,3`），
   从任何工作目录启动都一样。
3. 换自己的图：替换 `images/1`、`images/2`、`images/3` 里的图即可（每个目录里
   文件名排序后前两张 = 一组 Bottom / Top；`--pair K` 取第 2K / 2K+1 张）。
3. 新电脑不需要装 HALCON，也不需要装 OpenVINO；只要把图放好就能跑。
   - VC142 运行库已经随目录带上（app-local）；如果被清理掉，装一次
     “Microsoft Visual C++ 2015-2022 Redistributable (x64)” 也行。
   - 首次跑 OpenVINO 会编一下 GPU 插件缓存，`--warmup 1` 就是为了把它排除在计时之外。

## 3. 用法

```
ELTiming.exe [options]

取图两种方式：
  （不给参数）                 默认读 exe 目录下的 images/1,2,3（相对路径），
                               每个目录取文件名排序后的前两张当 Bottom / Top
  --dirs D1 D2 D3 [--pair K]   三个目录各按文件名排序取第 2K / 2K+1 张
                               （第 2K 张 = Bottom1..3，第 2K+1 张 = Top1..3，K 从 0 起）
  --images B1 B2 B3 T1 T2 T3   六个图直接给（Bottom1,2,3,Top1,2,3）

其它：
  --script <EL.hdev>           默认 <exe目录>/hdev/EL.hdev
  --model  <semseg xml>        默认 <exe目录>/config/AlgConfig/semseg_576_int8.xml
  --iters  <n>                 计时轮数，默认 5
  --warmup <n>                 预热轮数（不计数），默认 1
  --retries <n>                单轮失败后的重试次数，默认 2（见下面"已知抖动"）
  --quiet                      只打印汇总
```

例子：

```powershell
# 三个采集目录，第 1 组图，跑 10 轮
ELTiming.exe --dirs D:\data\1 D:\data\2 D:\data\3 --pair 0 --iters 10

# 直接给六个图
ELTiming.exe --images b1.png b2.png b3.png t1.png t2.png t3.png --iters 5
```

输出形如：

```
script : ...\deploy\hdev\EL.hdev
model  : ...\deploy\config\AlgConfig\semseg_576_int8.xml
Bottom: ...\1\20261126_210252_578_Back_opposing_whiteLight.png
...
input  : 6 个对象（Top1..3 + 镜像后的 Bottom1..3）
warmup 1 ...
iter  1 :  34752.2 ms
...
Detection_process: 3 轮（预热 1 轮）
  min 34711.3 ms / avg 34743.2 ms / median 34752.2 ms / max 34766.2 ms
```

退出码：`0` 成功，`1` 参数错，`2` `Detection_init` 失败，`3` `Detection_process` 失败，
`4` 引擎/HALCON 异常（异常信息会打印出来）。

## 4. 已知抖动（工具已经兜住）

新目录/新机器上，`Detection_process` 偶发在第一轮失败，报
`Wrong value of control parameter 2 Detection_process get_dict_object`——
实际上是包里的 `semseg_predict` 首次推理没写回 `LabelImage`（同一目录同一组图
大部分时候正常，连跑多次都成功）。工具默认 `--retries 2` 会对失败的轮次重试，
汇总行会打印 `重试 N 次`；根因仍在排查中。

## 5. 实现要点

- 输入图按 `EL.hdev` 的 `main` 原样构造：`Top1..3` 一组、`Bottom1..3` 一组，
  Bottom 用 `mirror_image(..., 'column')` 镜像后 `concat_obj` 成 **6 个对象**。
- `ParmDict` 写成 `{Model:{Path:{Value:<模型绝对路径>}}}`，`LoadParam` 读的就是这条链，
  所以模型路径与当前工作目录无关——新电脑上把目录放哪儿都行。
- 引擎开 `ignore_unresolved_lines` / `ignore_invalid_lines`，与
  `integrations/MLDefectDetection` 的集成保持一致（本机缺 GPU 后端时不会整体失败）。
- 每轮都新建 `HDevProcedureCall`（引擎的调用帧随作用域释放），字典句柄
  `ResourceDictHandle` 由 `Detection_init` 返回后一直传回去。
