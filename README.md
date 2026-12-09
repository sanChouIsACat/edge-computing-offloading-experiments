# nes-exps-offline

边缘流处理算子放置的**离线**实验工程：**C++ 只实现内核/算法，Python 负责数据生成、编排、评分和输出**。C++ 内核包含 MGPA、精确 ILP 与 5 个适配后的 baseline；Python 负责拓扑/执行图生成、实例写出、调用 kernel、计算归一化 W（基于 `eq:stream_target`）、画柱状图/热力图、写 CSV。

## 架构

```
template/*.yaml
   │  Python: config/topology/graph
   ▼
CSV instance (nodes/links/operators/edges/pins/params)
   │  Python: kernel.run_kernel
   ▼
C++ kernel (MGPA / ILP / RTR-W / MST-Greedy / SOO / NEMO-GEN / CESP)
   │  placement.csv / payments.csv / metrics.csv
   ▼
Python: W 评分、CSV、SVG 柱状图/热力图
   ▼
output/<run>/{baseline对比,放置阶段耗时,最优GAP}/...
```

**内核输入与 MGPA 完全一致**：拓扑（节点 F/M/α/kind/name、链路）、执行图（逐算子 F/M、边、pin）、β/γ/支付网格。baseline 缺失的参数（带宽、速率、选择性、DAF、层标签等）在 C++ 内核中**按固定默认值硬编码**；多余的列/字段被内核忽略。

## 构建

C++ 内核（首次配置会通过 FetchContent 拉取并编译 HiGHS v1.11.0，需要网络；之后增量很快）：

```bash
cmake -S . -B build -G Ninja
cmake --build build -j
./build/offline_tests
```

Python 依赖：

```bash
python3 -m pip install -r requirements.txt
```

## 运行

```bash
# baseline 对比：MGPA + RTR-W / MST-Greedy / SOO / NEMO-GEN / CESP
python3 run.py baseline --run-name demo --baseline.c-start 2 --baseline.c-end 8 --baseline.c-step 2

# 放置阶段耗时：C × 执行图节点数
python3 run.py latency --run-name demo --latency.c-start 2 --latency.c-end 8 \
  --latency.node-start 4 --latency.node-end 16 --latency.samples 5 --latency.debug false

# 最优 GAP：ILP vs MGPA
python3 run.py gap --run-name demo --gap.c-start 2 --gap.c-end 8 \
  --gap.node-start 4 --gap.node-end 16 --gap.samples 5 --gap.debug false

# 可选：覆盖 ILP 时间上限、调整 MGPA 超时、直接输出到 output/最优GAP
python3 run.py gap --run-name demo-300 --gap.c-start 2 --gap.c-end 8 \
  --gap.node-start 4 --gap.node-end 16 --gap.samples 5 \
  --gap.ilp-time-limit 1800 --gap.mgpa-timeout 1800 --gap.flat-output true
```

GAP 默认接受 ILP 返回的合法完整解（包括 `time_limit` 时找到的可行解），**不要求证明最优**；
如需严格最优，传 `--gap.accept-approximate false`。
CSV 中每个算法行的 `status` 为 `ok` / `approx`（ILP 未证明最优但有合法解）/ **`TO`（超时）** / `NA`（未找到/不可行）；
`gap_status` 是整格的 gap 状态；`ilp_status`、`mgpa_status` 记录原始状态。
`approx` 的 gap 是“MGPA 相对 ILP 可行解”的差，可能为负。热力图中 `TO` 用橙色、`NA` 用灰色。

全局参数：`--run-name`（默认 `run`）、`--template-dir`（默认 `template`）、`--output-dir`（默认 `output`）、`--kernel`（默认 `build/kernel`，也可用 `NES_KERNEL` 环境变量）。

## 算法与硬编码默认值

| 算法 | 来源 | 缺失参数的处理（硬编码） |
|---|---|---|
| MGPA | 本文 | 正常机制；支付/报价完整 |
| ILP | 归一化 W | 精确 MILP；临时节点按自有节点、真实 α |
| RTR-W | Veith'18 | hop latency=1，无带宽/速率；逆拓扑 RTR + 静态响应时间代理 |
| MST-Greedy | Lambert'20 | 链路带宽=1、边权=1、单副本；槽位由 F/M 推导；GreedySlots/Distance |
| SOO | SOO'21 | 节点名前缀映射 Cloud/Fog/Car；rate/selectivity=1、B=1；每源流边割 + 副本折叠 |
| NEMO-GEN | NEMO'24 | 通用 DAG 用 NEMO-GEN（单副本、容量惩罚最近邻，ρ=1）；不做 DAF/复制 |
| CESP | CESP'20 | CESP-lite MILP；AR/选择性/压缩=1，CPU 单价=α，Mem/BW=0，hop 时延 |

注意：RTR-W/MST-Greedy/SOO/NEMO-GEN/CESP 是**适配版**，不是逐行复现论文；SOO/CESP 的简化最多，详见 [baseline 模型对齐](document/baseline模型对齐.md)。

## 目录

```
CMakeLists.txt
src/
  core/                 类型、拓扑、执行图、放置/支付/输入、W 评测、合法性
  algorithms/mgpa/      MGPA
  algorithms/ilp/       归一化 W 的精确 MILP（HiGHS）
  algorithms/baselines/ RTR-W/MST-Greedy/SOO/NEMO-GEN/CESP
  kernel/               CSV 内核实例读写 + kernel CLI
tests/                  C++ 单测（45 个）
python/nes_offline/     Python 编排：config/topology/graph/instance/kernel/evaluate/plot/render/experiments/cli
python/tests/           Python 单测（9 个）
template/               topology（cloud_nodes/stations/cars_per_station/stations_per_edge）、specs、{baseline,latency,gap}_graph（仅 nodes/mode）
document/               设计决策、启动、源码讲解、output、baseline 对齐
run.py                  Python 入口
run_tests.py            Python 测试入口
```

## 测试

```bash
./build/offline_tests      # C++ 45 passed
python3 run_tests.py       # Python 9 passed
```

C++ 覆盖 MGPA、ILP（与暴力枚举对照）、5 个 baseline 的合法性/确定性；Python 覆盖拓扑/执行图生成、W 评分、kernel 集成、baseline/latency/gap 编排。

## 评分与展示

本工程把 `eq:stream_target` 的两项都按自然上界归一化，使 β 成为真正的权重：

```text
L = Σ_o locality(o)                    # 局部性和
C = Σ_o F_o(o) * c_n                   # 部署成本和
L_max = |E|                             # 每个下游边最多贡献 1
C_max = Σ_o F_o(o) * max_n c_n          # 忽略容量/pin/可达性，全部放最贵节点
W = beta * L/L_max - (1-beta) * C/C_max
```

W 仍在 `[-(1-beta), beta]` 内，可能为负；归一化 W（展示用）为：

```text
normalized_score = W + (1-beta)
                 = beta * L/L_max + (1-beta) * (1 - C/C_max)   # [0,1]
```

`C_max` 是成本上界，不是可行部署；`L_max` 是局部性上界。CSV 同时保留 `raw_score`（W）与 `normalized_score`；柱状图/热力图默认用 `normalized_score`。论文中的原始 `eq:stream_target` 若未除以 `L_max/C_max`，需要同步更新。

## 文档

- [设计决策](document/设计决策.md)
- [启动文档](document/启动文档.md)
- [源码讲解](document/源码讲解.md)
- [output 文档](document/output文档.md)
- [五篇 baseline 模型对齐](document/baseline模型对齐.md)
- [与离线实验详细安排的偏离项审计](document/偏离项审计.md)

## 说明

- 拓扑按文档字面实现为无向全连接；edge 只连 charger 网关（已确认）；`edge_connects_station_cars: true` 可改为直连站内 car。
- GAP 的 ILP 按 `|O|≤25、|N|≤80` 设计；超时/未证明最优记 NA。
- 首次构建需要网络拉取 HiGHS；如已有源码，可加 `-DFETCHCONTENT_SOURCE_DIR_HIGHS=/path/to/HiGHS`。
