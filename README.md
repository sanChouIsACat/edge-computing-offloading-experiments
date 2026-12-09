# nes-exps-offline

边缘流处理算子放置的**离线**实验工程：用 C++ 实现 MGPA、baseline 与 ILP，在合成拓扑/执行图上评价 `paper.tex` 的 `eq:stream_target`，输出柱状图、热力图与 CSV。

当前状态：**MGPA 核心、拓扑/执行图生成、评测、YAML 配置、CLI、baseline 对比、放置耗时与最优 GAP 三个实验已完成**（64 个单测）；三个外部 baseline 算法按当前决定暂不接入（baseline 实验为 MGPA-only），接口已预留。设计口径见 [设计决策](document/设计决策.md)，使用见 [启动文档](document/启动文档.md)，五篇 baseline 的模型对齐见 [baseline 模型对齐](document/baseline模型对齐.md)。

## 快速开始

首次配置会通过 CMake FetchContent 拉取并编译 HiGHS（ILP/GAP 使用），需要网络；之后增量构建很快。

```bash
cmake -S . -B build -G Ninja
cmake --build build -j
./build/offline_tests

# baseline 对比（当前只有 MGPA）
./build/offline_exp baseline --run-name demo --baseline.c-start 2 --baseline.c-end 8 --baseline.c-step 2

# 放置阶段耗时热力图
./build/offline_exp latency --run-name demo --latency.c-start 2 --latency.c-end 8 \
  --latency.node-start 4 --latency.node-end 16 --latency.samples 5

# 最优 GAP（ILP vs MGPA，三张热力图）
./build/offline_exp gap --run-name demo --gap.c-start 2 --gap.c-end 8 \
  --gap.node-start 4 --gap.node-end 16 --gap.samples 5
```

输出在 `output/<run-name>/`，结构见 [output 文档](document/output文档.md)。

也可以直接用 CTest：

```bash
cd build && ctest --output-on-failure
```

ASan/UBSan：

```bash
cmake -S . -B build-asan -G Ninja -DCMAKE_BUILD_TYPE=Debug \
  -DCMAKE_CXX_FLAGS="-fsanitize=address,undefined -fno-omit-frame-pointer"
cmake --build build-asan -j
./build-asan/offline_tests
```

## 目录

```
CMakeLists.txt
src/
  core/                 类型、规格、拓扑、执行图、放置/支付/输入、评测
  generators/           拓扑/执行图生成、可行性
  algorithms/mgpa/      MGPA
  algorithms/ilp/       eq:stream_target 的精确 MILP（HiGHS）
  experiments/          baseline、latency、gap
  io/                   YAML、配置加载、文本/CSV/SVG/柱状图/热力图
  cli/                  offline_exp
tests/                  单测（64 个）
template/               topology/specs/{baseline,latency,gap}_graph
document/               设计决策、启动、源码讲解、output
```

后续：接入三个外部 baseline 算法（用户确定选型后）。

## 当前已确认的关键口径

- 物理拓扑按文档字面实现为**无向全连接**：云内全连接、云-边完全二部、边-站（每边 E 站，默认 edge↔charger 网关）、站内 charger+D 车全连接、边层不互联；无向边存双向弧。`edgeConnectsStationCars=true` 可让 edge 直连站内每个 car。
- 逐算子 `F_o/M_o`，从 `specs.yaml` 的模板采样；真正的 2D 背包与内存约束。
- 评价用 `eq:stream_target`，临时节点的 `c_n` 取真实 α；支付/单价单独记录。
- baseline 与 ILP 把临时节点当作自有节点处理（后续实现）。
- ILP 限制在 `|O|≤25`、`|N|≤80`，超时/未证明最优记 `NA`。

## 说明

- 仓库根目录的 `paper.tex`、`离线实验详细安排.md` 是指向外部路径的 symlink，仅作输入参考，不纳入 git。
- MGPA 核心改编自 NebulaStream（Apache-2.0），保留原许可头；独立工程不链接 NebulaStream 的其他模块。
