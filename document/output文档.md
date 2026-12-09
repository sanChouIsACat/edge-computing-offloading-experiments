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

每个算法目录（如 `mgpa/`）由内核和 Python 写出：

| 文件 | 含义 |
|---|---|
| `placement.csv` | `operator,node` |
| `payments.csv` | 临时节点支付；非 MGPA 为空表头 |
| `metrics.csv` | key/value：algorithm/status/score/avg_hops/time_ms/payment_total/native.* |
| `placement.txt` | 文档格式的 `node_x -> 节点名` |
| `python_metrics.csv` | Python 独立计算的 score/avg_hops/time/status（交叉校验） |

`metrics.csv` 的 `score` 用 `eq:stream_target`；临时节点用真实 α。`payment_total` 是 MGPA 平台支付，不混进 W。

## 1. baseline

```
output/<run>/baseline/
├── graph.txt                     # 执行图实例（逻辑 pin 在最小 C 的 NodeId）
├── scores.csv                    # 汇总
├── <C>.svg                       # 每个 C 一张柱状图（mgpa+b1..b5）
└── stations_<C>/
    ├── topology.txt
    ├── graph.txt
    ├── instance/                 # 内核实例 CSV
    ├── mgpa/ b1/ b2/ b3/ b4/ b5/
    │   ├── placement.csv / placement.txt
    │   ├── payments.csv
    │   ├── metrics.csv
    │   └── python_metrics.csv
```

### `scores.csv`

| 列 | 含义 |
|---|---|
| `algorithm` | mgpa/b1..b5 |
| `stations` | C |
| `score` | 该 C 的 W 总分（失败为 NA） |
| `time_ms` | 内核算法墙钟时间 |
| `status` | ok / NA: ... |

### 柱状图

横轴算法，纵轴 W；含 0 基线；NA 灰柱；标题 `stations=<C>`。

## 2. latency

```
output/<run>/latency/
├── mgpa.svg b1.svg ... b5.svg    # 每个算法一张热力图，共享色标
├── times.csv
└── stations_<C>_nodes_<N>/        # 仅 --latency.debug true
    ├── topology.txt
    ├── graph.txt
    ├── instance/
    └── <algo>/placement.txt + 内核输出
```

### `times.csv`

| 列 | 含义 |
|---|---|
| `algorithm` | mgpa/b1..b5 |
| `stations` | C（x 轴） |
| `nodes` | 执行图节点总数（y 轴，含 source/sink） |
| `time_ms` | 该单元 `repeats` 次计时的中位数 |
| `score` | 该单元的 W（辅助列） |
| `status` | ok / NA: ... |

### 热力图

- x=C，y=执行图节点数；
- 颜色=耗时，按**所有算法共享**的 min/max 归一化；
- 灰色 NA；
- 每个算法一张 `<algo>.svg`。

## 3. gap

```
output/<run>/gap/
├── ILP.svg                       # ILP 最优分数
├── MGPA.svg                      # MGPA 分数
├── gap.svg                       # (ILP-MGPA)/|ILP|
├── gap.csv
└── stations_<C>_nodes_<N>/        # 仅 --gap.debug true
    ├── topology.txt
    ├── graph.txt
    ├── instance/
    ├── ilp/placement.txt + 内核输出
    └── mgpa/placement.txt + 内核输出
```

### `gap.csv`

| 列 | 含义 |
|---|---|
| `stations` | C（x） |
| `nodes` | 执行图节点数（y） |
| `ilp_score` | ILP 的 W |
| `mgpa_score` | MGPA 的 W |
| `gap` | `(ILP−MGPA)/|ILP|`；`|ILP|<1e-9` 时用绝对差 |
| `ilp_ms` | ILP 建模+HiGHS |
| `mgpa_ms` | MGPA |
| `status` | ok / NA: ... |

### 三张热力图

x=C，y=执行图节点数；ILP/MGPA/gap **各自**按自己的 min/max 归一化；NA 灰色。

## 4. 状态与失败

- `ok`：算法输出合法，W 成功。
- `NA: ...`：图不可行、内核失败、ILP 超时/未证明最优等。
- latency 的共享色标只统计成功单元；全失败时色标为 0–1。
- 写入失败会直接抛错，不静默产生空结果。
