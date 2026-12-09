# output 文档

所有结果在 `output/<编排名称>/<实验名称>/`。`<编排名称>` 是命令行 `--run-name`；实验名称当前为 `baseline`、`latency`。目录不存在时自动创建；同一编排名称重复运行会覆盖同名文件。

## 1. baseline

```
output/<run>/baseline/
├── graph.txt                     # repeat 0 的执行图实例（source/sink pin 在最小 C 的 NodeId）
├── graph_r<r>.txt                # repeat r>0 的执行图实例
├── scores.csv                    # 汇总
├── <C>.svg                       # 每个 C 一张柱状图
└── stations_<C>/
    ├── topology.txt              # 该 C 的拓扑实例
    └── mgpa/
        ├── placement.txt         # repeats == 1 时的放置
        ├── metrics.csv           # repeats == 1 时的指标（一行）
        └── repeat_<r>/            # repeats > 1 时每个 repeat 一套
            ├── placement.txt
            └── metrics.csv
```

### `scores.csv`

| 列 | 含义 |
|---|---|
| `algorithm` | 当前为 `MGPA`；接入 baseline 后每行一个算法 |
| `stations` | C |
| `score` | 该 C 上所有 repeat 的 `eq:stream_target` 均值 |
| `time_ms` | 算法墙钟时间均值（不含生成/评测/写盘） |
| `status` | `ok` / `partial`（部分 repeat 失败）/ `NA` |

### `mgpa/metrics.csv`

| 列 | 含义 |
|---|---|
| `repeat` | repeat 编号；`mean` 为均值行（仅 repeats>1） |
| `algorithm` | `MGPA` |
| `stations` | C |
| `score` | `eq:stream_target` 总值 |
| `avg_hops` | 所有边的平均最短跳数（同节点记 0） |
| `time_ms` | `placeMGPA` 墙钟时间 |
| `baseline_ms` | Alg.1 阶段耗时 |
| `knapsack_ms` | 逐临时节点背包 + 迁移耗时 |
| `payment_ms` | 关键值支付耗时 |
| `payment_reruns` | 支付积分的重算次数 |
| `payment_total` | `Σ t_i`（临时节点的总支付） |
| `status` | `ok` / `NA: ...` |

注意：`score` 用真实 α 作为临时节点的 `c_n`；`payment_total` 是平台实际支付，单独记录，不混进 `eq:stream_target`。

### 柱状图 `<C>.svg`

- 横坐标：算法名（当前只有 `MGPA`）；
- 纵坐标：score，含 0 基线；负分柱向下；
- NA 为灰色 `NA` 柱；
- 图标题 `stations=<C>`。

### `topology.txt` / `graph.txt` / `placement.txt`

按 `离线实验详细安排.md` 的文本可视化约定：

- 拓扑节点：`cloud_1[内存：32G，CPU核心数量：16，运营成本：1元/秒]`；边 `cloud_1 -> edge_1`（无向边存双向弧，所以会出现两条）。
- 执行图节点：`node_1{需求内存：1G，需求核心：1}`；边 `node_1 -> node_2`。
- 放置：`node_1 -> charger_1`。

## 2. latency

```
output/<run>/latency/
├── MGPA.svg                      # 热力图（当前一个算法一张）
├── times.csv                     # 详细数据
└── stations_<C>_nodes_<N>/        # 仅 --latency.debug true
    ├── topology.txt
    ├── graph.txt
    └── mgpa/
        ├── placement.txt
        └── metrics.csv
```

### `times.csv`

| 列 | 含义 |
|---|---|
| `algorithm` | `MGPA` |
| `stations` | C（x 轴） |
| `nodes` | 执行图算子总数（y 轴，含 source/sink） |
| `time_ms` | 该单元 `repeats` 次计时的中位数 |
| `score` | 该单元的平均 score（辅助列） |
| `status` | `ok` / `NA: ...`（图不可行或放置失败） |

### `MGPA.svg`

- x 轴：C；y 轴：执行图节点数；
- 颜色：耗时，按**所有算法共享**的 min/max 归一化（当前只有 MGPA，因此是它自己的范围）；
- 灰色 `NA` 单元；
- 底部有色标与 min/max（ms）。

### 热力图规则

- 图的每个 N 在最小 C 生成一次，之后对每个 C `repinGraph`；
- 同一 N 的图结构固定；若在最小 C 就不可行，该 N 的所有 C 单元都是 NA；
- `debug=true` 时每个单元写实例；`false` 时只写热力图和 CSV。

## 3. GAP

```
output/<run>/gap/
├── ILP.svg                       # ILP 最优分数热力图
├── MGPA.svg                      # MGPA 分数热力图
├── gap.svg                       # (ILP - MGPA) / |ILP| 热力图
├── gap.csv                       # 详细数据
└── stations_<C>_nodes_<N>/        # 仅 --gap.debug true
    ├── topology.txt
    ├── graph.txt
    ├── ilp/placement.txt
    ├── mgpa/placement.txt
    └── metrics.csv
```

### `gap.csv`

| 列 | 含义 |
|---|---|
| `stations` | C（x 轴） |
| `nodes` | 执行图算子总数（y 轴，含 source/sink） |
| `ilp_score` | ILP 最优放置的 `eq:stream_target` 分数 |
| `mgpa_score` | MGPA 放置的分数 |
| `gap` | `(ILP − MGPA) / |ILP|`；`|ILP| < 1e-9` 时为绝对差 |
| `ilp_ms` | ILP 建模 + HiGHS 求解的墙钟时间 |
| `mgpa_ms` | MGPA 墙钟时间 |
| `status` | `ok` / `NA: ...`（ILP 超时/未证明最优、MGPA 失败、图不可行） |

### 三张热力图

- 横轴 C，纵轴执行图节点数；
- `ILP.svg`、`MGPA.svg`、`gap.svg` 各自按自己的 min/max 归一化（与 latency 的“多算法共享色标”不同，GAP 是三个不同指标）；
- 灰色 `NA`；底部色标给出该图的 min/max。

### debug

`stations_<C>_nodes_<N>/` 下是拓扑、该 C 下重绑 pin 的执行图、ILP/MGPA 放置与 `metrics.csv`（两行，algorithm=ILP/MGPA）。

## 4. 状态与失败

- `ok`：放置合法且评分成功。
- `partial`：baseline 的多个 repeat 中部分失败；均值只统计成功的 repeat。
- `NA`：拓扑/图生成失败、MGPA 抛 `PlacementFailure`、ILP 超时等；CSV 写 `NA`，图里灰色。
- 写入失败（磁盘/权限）会直接抛错，不会静默产生空结果。
