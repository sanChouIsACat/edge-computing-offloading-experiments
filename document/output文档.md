# output 文档

所有结果在 `output/<编排名称>/<实验名称>/`。`<编排名称>` 是 `--run-name`；实验名称为 `baseline`、`latency`、`gap`。目录自动创建；同名重跑会覆盖同名文件。

## 0. 通用：内核实例与输出

每个采样实例的目录（`instance/`）是 Python 写给 C++ 内核的唯一接口：

| 文件 | 列 | 含义 |
|---|---|---|
| `nodes.csv` | `id,name,kind,compute,memory,cost` | 物理节点；kind 为 STABLE/TEMPORARY |
| `links.csv` | `from,to` | 有向弧（无向边存两条） |
| `operators.csv` | `id,compute,memory` | 逐算子 F_o/M_o |
| `edges.csv` | `producer,consumer` | 执行图边 |
| `pins.csv` | `operator,node` | source/sink pin |
| `params.txt` | key=value | `beta`/`hop_decay`/`alpha_bar`/`bid_step`；gap 额外有 `ilp_time_limit_s`/`ilp_mip_gap` |

每个算法目录（如 `MGPA/`）由内核和 Python 写出：

| 文件 | 含义 |
|---|---|
| `placement.csv` | `operator,node` |
| `payments.csv` | 临时节点支付；非 MGPA 为空表头 |
| `metrics.csv` | key/value：algorithm/status/score/normalized_score/cost_max/locality_max/avg_hops/time_ms/payment_total/native.* |
| `placement.txt` | 文档格式的 `node_x -> 节点名` |
| `python_metrics.csv` | Python 独立计算的 score/avg_hops/time/status（交叉校验） |

`metrics.csv` 的 `score` 是原始 W（`eq:stream_target`，可能为负），`normalized_score` 是 [0,1] 归一化 W（排序不变）；临时节点用真实 α。`cost_max`/`locality_max` 是归一化用的自然上界。

## 1. baseline

```
output/<run>/baseline对比/
├── graph.txt                     # 执行图实例（逻辑 pin 在最小 C 的 NodeId）
├── <C>.svg                       # 每个 C 一张柱状图（MGPA+RTR-W、MST-Greedy、SOO、NEMO-GEN、CESP）
└── <C>/                          # 采样实例参数就是 C
    ├── topology.txt
    ├── instance/                 # 内核实例 CSV
    ├── metrics.csv               # 该采样点每个算法的评价值
    ├── MGPA/ RTR-W/ MST-Greedy/ SOO/ NEMO-GEN/ CESP/
    │   ├── placement.csv / placement.txt
    │   ├── payments.csv
    │   ├── metrics.csv
    │   └── python_metrics.csv
```

### `<C>/metrics.csv`

| 列 | 含义 |
|---|---|
| `algorithm` | MGPA / RTR-W / MST-Greedy / SOO / NEMO-GEN / CESP |
| `raw_score` | 原始 W（可能为负） |
| `normalized_score` | 归一化 W，[0,1] |
| `time_ms` | 内核算法墙钟时间 |
| `status` | ok / NA: ... |

### 柱状图

横轴算法，纵轴归一化 W（[0,1]）；NA 灰柱；标题 `stations=<C> normalized W`；文件名为 `<C>.svg`。

## 2. latency

```
output/<run>/放置阶段耗时/
├── MGPA.svg RTR-W.svg MST-Greedy.svg SOO.svg NEMO-GEN.svg CESP.svg    # 每个算法一张热力图，共享色标
├── times.csv
└── <C>_<N>/                       # 仅 --latency.debug true
    ├── topology.txt
    ├── graph.txt
    ├── instance/
    └── <algo>/placement.txt + 内核输出
```

### `times.csv`

| 列 | 含义 |
|---|---|
| `algorithm` | MGPA / RTR-W / MST-Greedy / SOO / NEMO-GEN / CESP |
| `stations` | C（x 轴） |
| `nodes` | 执行图节点总数（y 轴，含 source/sink） |
| `time_ms` | 该单元 `repeats` 次计时的中位数 |
| `raw_score` | 原始 W（辅助列） |
| `normalized_score` | 归一化 W（辅助列） |
| `status` | ok / NA: ... |

### 热力图

- x=C，y=执行图节点数；
- 颜色=耗时，按**所有算法共享**的 min/max 归一化；
- 灰色 NA；
- 每个算法一张 `<algo>.svg`。

## 3. gap

```
output/<run>/最优GAP/
├── ILP.svg                       # ILP 最优分数
├── MGPA.svg                      # MGPA 分数
├── gap.svg                       # (ILP-MGPA)/|ILP|
├── gap.csv
└── <C>_<N>/                       # 仅 --gap.debug true
    ├── topology.txt
    ├── graph.txt
    ├── instance/
    ├── ILP/placement.txt + 内核输出
    └── MGPA/placement.txt + 内核输出
```

### `gap.csv`

长表，每个单元两行（ILP、MGPA）：

| 列 | 含义 |
|---|---|
| `algorithm` | ILP / MGPA |
| `stations` | C（x） |
| `nodes` | 执行图节点数（y） |
| `score` | 该算法的归一化 W |
| `raw_score` | 该算法的原始 W |
| `time_ms` | 该算法耗时 |
| `gap` | 归一化 W 的 `(ILP−MGPA)/|ILP|`；`|ILP|<1e-9` 时用绝对差 |
| `status` | ok / NA: ... |

### 三张热力图

x=C，y=执行图节点数；ILP/MGPA 是归一化 W，gap 由归一化 W 计算；三张图各自按 min/max 着色；NA 灰色。

## 4. 归一化 W

原始 W 可能为负；CSV/图表额外给 `normalized_score`：

```text
C_max = Σ_o F_o(o) * max_n c_n
L_max = |E|
W_min = -(1-beta) * C_max
W_max = beta * L_max
normalized_score = (W - W_min) / (W_max - W_min)
```

`C_max` 忽略容量/pin/可达性，只是成本上界；`L_max` 是局部性上界。`normalized_score` 与 W 排序一致；baseline 柱状图、gap 的 ILP/MGPA 图默认用它，原始 `raw_score` 仍保留。

## 5. 状态与失败

- `ok`：算法输出合法，W 成功。
- `NA: ...`：图不可行、内核失败、ILP 超时/未证明最优等。
- latency 的共享色标只统计成功单元；全失败时色标为 0–1。
- 写入失败会直接抛错，不静默产生空结果。
