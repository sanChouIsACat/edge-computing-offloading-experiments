# nes-exps-offline

边缘流处理算子放置的**离线**实验工程：用 C++ 实现 MGPA、baseline 与 ILP，在合成拓扑/执行图上评价 `paper.tex` 的 `eq:stream_target`，输出柱状图、热力图与 CSV。

当前状态：**MGPA 核心、拓扑/执行图生成器、评测与文本可视化已完成**（53 个单测）；实验编排、baseline、ILP 与 CSV/SVG 输出尚未实现。设计口径见 [document/设计决策.md](document/设计决策.md)。

## 构建与测试

```bash
cmake -S . -B build -G Ninja
cmake --build build -j
./build/offline_tests
```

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
  core/                 基础类型、规格模板、物理拓扑、执行图、放置/支付/输入、评测
  generators/           拓扑生成、执行图生成、stable-only 可行性判定
  algorithms/mgpa/      MGPA（Alg.1 baseline + Alg.2 增量放置 + 关键值支付）
  io/                   拓扑/执行图/放置的文本可视化
tests/                  单测（53 个：移植自 NES 的 MGPA 用例 + 生成器/评测用例）
document/               设计决策等中文文档
```

后续会加入 `src/experiments/`、`src/cli/`、YAML/CSV/SVG 与 `template/`、`output/`，并按 `离线实验详细安排.md` 实现三个实验。

## 当前已确认的关键口径

- 物理拓扑按文档字面实现为**无向全连接**：云内全连接、云-边完全二部、边-站（每边 E 站，默认 edge↔charger 网关）、站内 charger+D 车全连接、边层不互联；无向边存双向弧。`edgeConnectsStationCars=true` 可让 edge 直连站内每个 car。
- 逐算子 `F_o/M_o`，从 `specs.yaml` 的模板采样；真正的 2D 背包与内存约束。
- 评价用 `eq:stream_target`，临时节点的 `c_n` 取真实 α；支付/单价单独记录。
- baseline 与 ILP 把临时节点当作自有节点处理（后续实现）。
- ILP 限制在 `|O|≤25`、`|N|≤80`，超时/未证明最优记 `NA`。

## 说明

- 仓库根目录的 `paper.tex`、`离线实验详细安排.md` 是指向外部路径的 symlink，仅作输入参考，不纳入 git。
- MGPA 核心改编自 NebulaStream（Apache-2.0），保留原许可头；独立工程不链接 NebulaStream 的其他模块。
