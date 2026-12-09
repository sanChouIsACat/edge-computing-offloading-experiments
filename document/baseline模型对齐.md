# 五篇 baseline 的场景模型对齐与补法

> 对象：`baselines/` 下 Veith'18、Lambert'20、SOO'21、NEMO'24、CESP'20。
> 目的：先说明“他们的模型 vs 本工程当前实现”的差异，再给出可执行的适配/补法；本文档只做对齐，不改算法。
> 对齐基准：`document/设计决策.md` 与当前 `src/` 的实现（不是 `paper.tex` 的理想模型）。

---

## 0. 结论速览

| 论文 | 现模型能直接跑？ | 主要缺口 | 推荐落地 | 忠实度 |
|---|---|---|---|---|
| Veith'18 | 否 | 流速率/选择性/压缩/路由、链路带宽/时延、流→链路变量、M/M/1、动态内存 | **RTR-W**：逐算子贪心 + 静态响应时间代理 + 云兜底 | 中（保留 RTR 贪心，去掉排队/流映射） |
| Lambert'20 | 否 | 线性阶段、阶段副本数、槽位、完全图带宽、双线性 CP | **MST-Greedy**；精确 CP 只适合 `CHAIN` 小实例且 `r_i=1` | 中低（无副本；精确 CP 退化） |
| SOO'21 | 否 | Edge 不计算、按源流选边割、迁移子图复制、Fog→Cloud 带宽约束 | **SOO**：层映射 + 源流边割 + 副本折叠 | 中（复制/动态性丢失） |
| NEMO'24 | 否 | 仅 DAF、复制因子、多源、NCS 坐标、仅 C_t | **NEMO-DAF** 仅在标注 DAF/多源时；否则 **NEMO-GEN**（单副本容量惩罚最近邻） | 低（通用 DAG 不适用） |
| CESP'20 | 否 | 连续字节率/并行度、输入速率/选择性、参考 profiling、路径集合、公开单价 | **CESP** + 取整/修复 | 中（并行度/连续负载丢失） |

**一句话**：五篇都是“**合作型节点 + 单目标优化 + 更细的负载/网络模型**”；本文是“**自利临时节点 + W（跳数局部性 + 节点成本）+ 单副本任务放置**”。对齐的关键是补一张**派生输入**（链路带宽/时延、流模型、层角色、语义），再加一个**把副本/连续解折叠成单副本放置**的适配层，而不是改 MGPA/ILP 的核心。

---

## 1. 本工程当前模型（ground truth）

### 1.1 拓扑与节点

- 三层：cloud（`cloud_nodes`，全连接）、edge（`edge_count = ceil(stations / stations_per_edge)`，层内不互联）、charger（`stations`，稳定节点，source 宿主）、car（`stations * cars_per_station`，临时节点）。
- 云内全连接、云-边完全二部、edge↔charger（**只连 charger 网关，已确认**）、站内 charger+cars 全连接；无 edge↔edge。
- 节点只有 `F_n`（核）、`M_n`（GiB）、`α`（stable=1.0，car=0.1）、`kind`（STABLE/TEMPORARY）。
- **没有**链路带宽/时延：`Topology::Link` 只有 `from/to`；`specs.yaml` 里虽然有 `up_mbps/down_mbps`，但 `SpecSheet` / `ConfigLoader` **只读 cpu/memory_gb，带宽字段被丢弃**。

### 1.2 执行图

- 任意 DAG；`sources` 默认 1，source i pin 到 `charger_i`，sink pin 到 `cloud_sinkCloud`。
- 逐算子只有 `(F_o, M_o)`；**没有**流速率、选择性、压缩率、路由概率、算子语义（source/transform/aggregate/DAF）。
- 单副本：一个算子只放一个节点；**没有**副本/并行度/连续负载份额。
- `nodes` 含 source 与 sink；图在 C 扫描时结构固定（Python 写实例时只把逻辑 pin 映射到当前 layout 的 NodeId）。

### 1.3 目标与约束

- 目标 `W`：`β·Σ_{下游节点} γ^d/(k+1) − (1−β)·F_o·c_n`；总分 `ΣW`。
- 约束：完备性、可达性（`L+`）、F/M 容量；**没有**链路带宽、服务率/排队、路径、流守恒、复制约束。
- 评价：临时节点用真实 α；baseline/ILP 按约定把临时节点当自有节点、不算支付。
- 规模：`|O|≤25、|N|≤80` 用于精确 ILP；更大规模用 NA/超时。

### 1.4 因此，baseline 需要而当前没有的输入

| 输入 | Veith'18 | Lambert'20 | SOO'21 | NEMO'24 | CESP'20 | 当前状态 |
|---|---|---|---|---|---|---|
| 链路带宽/时延 | ✓ | ✓ | ✓ | 时延（NCS） | ✓ | 无（specs 字段被丢弃） |
| 流速率/选择性/压缩 | ✓ | 边权 β | ✓ | 链路权重 | ✓ | 无 |
| 算子语义（DAF/聚合） | — | — | 可复制性 | ✓ | — | 无 |
| 路径集合 | ✓ | — | — | — | ✓ | 无 |
| 副本/并行度 | — | ✓ | ✓（子图复制） | ✓ | ✓ | 无（单副本） |
| 货币单价 | — | — | 资源代价 | — | ✓ | 只有 α |

---

## 2. 五篇模型速览

| 维度 | Veith'18 | Lambert'20 | SOO'21 | NEMO'24 | CESP'20 |
|---|---|---|---|---|---|
| 拓扑 | 一般无向图 R，CPU/MIPS+Mem，链路带宽/时延 | 完全图，槽位+链路带宽 | Edge（不计算）/Fog/Cloud，Fog CPU/RAM，Fog→Cloud 带宽 | 地理分布式节点 + NCS 坐标，仅 C_t | IoT/MD/Cloud，CPU/Mem/V，路径带宽/时延 |
| 执行图 | DAG + 源/汇/变换，速率/选择性/压缩/路由 | 线性阶段链 + 阶段副本 r_i | DAG + 源流 S_j，选择性/边割 | DAG，源/汇 pin，DAF 可复制 | DAG + 速率/选择性/压缩/参考 profiling |
| 决策 | 算子→资源 + 流→链路 | 每阶段每节点副本数 x_{i,v} | 每源流选边割 + 迁移子图 | 复制因子 ρ + 副本放置 | 连续字节率 x(j,l) + 流分配 f |
| 目标 | 路径时延之和 | max MST（吞吐） | min RU=w_c·CRU+w_n·NRU | min 复制计划时延 | min ATT+C |
| 约束 | 服务率/链路不饱和/CPU/动态内存/链路/唯一性 | 槽位/带宽 | Fog 容量/B≤Bmax/可复制性 | 容量 | CPU/Mem/带宽/流守恒/源汇固定 |
| 动态性 | 静态 | 静态 | 按流率重调度 | 增量重优化 | 静态 |
| 战略/成本 | 无 | 无 | 资源代价（非货币） | 无 | 公开单价（非私有） |

---

## 3. 逐篇差异与补法

### 3.1 Veith'18

**他们的模型**：一般无向图 `R`；节点 `cpu_r`（MIPS）/`mem_r`；链路 `bdw/lat`；DAG `G=(O,S)`，算子 `cpu_o/mem_o` + 选择性 `ψ`、压缩 `ω`、路由概率 `ρ`；用 M/M/1 计算 `stime/ctime` 和动态内存；决策 `mo`（算子→资源）+ `ms`（流→链路）；目标最小化所有源—汇路径时延之和；约束含服务率稳定、链路不饱和、CPU、内存、链路容量、唯一性；SPDG 区域分解 + RTR/RTR+RP 贪心。

**与本文的关键差异**：

1. **输入**：Veith'18 需要每个算子的 `cpu_o/mem_o`、选择性、压缩率、路由概率、输入速率；本文只有静态 `F_o/M_o`，没有速率/选择性/压缩。
2. **网络**：Veith'18 有链路带宽/时延，并把流映射到具体链路（`ms`）；本文没有链路参数，放置只决定算子→节点。
3. **时延/内存**：Veith'18 是 M/M/1 排队时延 + 链路时延、动态队列内存；本文是跳数局部性 + 静态 F/M。
4. **目标**：Veith'18 最小化**路径**时延之和（共享算子/链路会重复计数）；本文 `ΣW` 按算子求和。
5. **约束**：Veith'18 有服务率/链路不饱和/链路容量；本文只有 F/M + 可达性。
6. **图结构**：Veith'18 假设 SPDG 才能做区域分解；本文任意 DAG。
7. **成本/机制**：Veith'18 无 α、无临时节点、无支付；本文有 `N_i`、α、MGPA。

**怎么补**：

- **RTR-W（推荐先做）**：
  - 用 BFS/逆拓扑序逐算子放置；候选节点用静态代理
    `rt(o,n) = F_o(o)/F_n(n) + hops(n, P(o'))`（或 `F_o(o)/F_n(n) + F_o(o)/B(n,P(o'))`，`B` 由 specs 的 up/down 推导；没有流大小时用 `F_o` 作数量级代理）；
  - 只保留 F/M/pin/可达性过滤；无可行节点回退到 stable 集合（对应 Veith'18 的云兜底）；
  - 输出单副本放置，用 W 评分；另报代理时延/平均跳数。
  - 这是 Veith'18 的 RTR 贪心 + 本文的静态资源模型，**不包含** M/M/1、`ms`、路径目标。
- **补输入（若要更接近 Veith'18）**：
  - 在 `NodeSpecTemplate` / `NodeSpec` 增加 `up_mbps/down_mbps`（当前 YAML 有、代码丢弃），派生 `B(n,n')=min(up_n, down_n')`、`lat=hop×δ`；
  - 在 graph 模板增加可选的 `rate/selectivity/compression/routing`，默认 1/1/1/均匀；
  - 有这些后再实现 M/M/1 的 `stime/ctime` 与动态内存；否则不要假装复现。
- **层映射**：Veith'18 无层；所有可计算节点（cloud/edge/charger/car）都可作为候选（car 按自有节点处理）；source/sink 仍 pin。
- **忠实度**：中。RTR-W 是“时延贪心”的静态代理版；full Veith'18 的排队/流映射/路径目标不可复现（除非补速率与链路数据）。

**不能对齐的**：流→链路变量 `ms`、SPDG 区域分解（任意 DAG 不一定 SPDG）、动态队列内存、路径级目标。

---

### 3.2 Lambert'20

**他们的模型**：完全图 `G^N`，节点有槽位 `s_v`、链路带宽 `b_uv`；线性阶段链 `S_0..S_N`，阶段副本数 `r_i`、放大系数 `α_i`；边权 `β_i D`；决策 `x_{i,v}`（阶段 i 在 v 的副本数）；目标 max MST；约束槽位 + 链路带宽；CP Optimizer 精确，另有 GreedySlots/GreedyDistance/GraphPartitioning 启发式。

**与本文的关键差异**：

1. **图结构**：Lambert'20 只适合**线性阶段链**；本文任意 DAG（chain/star/bus/layered）。
2. **副本**：Lambert'20 的核心是阶段副本数 `r_i`；本文单副本，没有阶段/副本概念。
3. **资源**：Lambert'20 只有槽位 + 链路带宽，不建模 CPU/内存；本文只有 F/M，没有链路带宽。
4. **拓扑**：Lambert'20 假设**完全图**且上下行对称；本文是稀疏的强连通图（edge 层不互联，经 cloud 转发）。
5. **目标**：Lambert'20 max MST（吞吐）；本文 max W（局部性+成本）。
6. **求解**：Lambert'20 用 CP（含双线性 `x_{i,u}x_{i+1,v}`）；我们只有 HiGHS MILP，MST-Exact 需要 CP-SAT 或 0/1 线性化。
7. **成本/机制**：Lambert'20 无 α/临时节点/支付。

**怎么补**：

- **MST-Greedy（推荐）**：
  - 用拓扑层（`LAYERED` 的 level，或 `CHAIN` 的每个算子）作为阶段；**强制 `r_i=1`**（每个阶段一个算子/副本）；
  - 槽位 `s_v = floor(F_n(v)/min_o F_o(o))` 或直接用 F/M 约束；
  - `b_uv` 由 specs 的 up/down 派生：直接边取 `min(up_u,down_v)`，非直连取最短路径的瓶颈带宽（把不完全图补成完全图）；
  - 按 GreedySlots/GreedyDistance 逐阶段放置；用 F/M/pin 过滤；输出单副本；评分 W；另算 MST 作为辅助指标。
- **MST-Exact（可选，小规模）**：
  - 只在 `CHAIN` 图上，`r_i=1`，用 CP-SAT 或把 `x_{i,u}x_{i+1,v}` 线性化为 0/1 变量；否则不要声称是 Lambert'20 的精确解。
  - 若允许 `r_i>1`，本文图没有副本，需要“副本展开 + 折叠”的额外口径；第一版不建议。
- **层映射**：所有节点；source/sink pin。
- **忠实度**：中低。MST-Greedy 保留“吞吐/MST 目标 + 带宽感知”，但丢掉了副本/并行度与精确 CP；MST-Exact 只在链式小实例上成立。

**不能对齐的**：阶段副本/并行度、槽位语义、完全图直连带宽、双线性 CP 的规模。

---

### 3.3 SOO'21

**他们的模型**：Edge（IoT，只产生数据、不计算）— Fog（有限 CPU/RAM）— Cloud（算力近似无限）；DAG + 源流 `S_j`、选择性、累积选择性、边数据率、边割；决策是**每条源流选一个边割**，把边割前的子图迁移到对应 Fog，边割后留 Cloud；目标 `min RU=w_c·CRU+w_n·NRU`（CRU=已用算力/总算力，NRU=带宽占用×时延/最小带宽时延）；约束 Fog 容量、`B≤B_max`、可复制性；RUminCut + dataMinCut + edgeCutMove 贪心。

**与本文的关键差异**：

1. **层角色**：SOO'21 的 Edge **不计算**，Fog 计算，Cloud 近似无限；本文的 charger 既是稳定计算节点又是 source 宿主，cloud 是 A 个有限节点，car 是可计算的临时节点。
2. **决策粒度**：SOO'21 按“源流 + 边割”复制/迁移子图；本文按任务单副本放置，不复制。
3. **成本**：SOO'21 是 CRU（算力倒数） + NRU（带宽/时延），不是 α、不是货币；本文 W 的 cost 是 `F_o·c_n`。
4. **约束**：SOO'21 有 `B≤B_max`；本文没有链路带宽约束。
5. **输入**：SOO'21 需要每源流的选择性/数据率/边割；本文没有源流/速率/选择性。
6. **动态性**：SOO'21 按流率变化重调度；本文静态实例。
7. **机制**：SOO'21 无临时节点私有成本/支付。

**怎么补**：

- **层映射（建议）**：
  - `Cloud` = 所有 cloud 节点（A 个）；
  - `Fog` = 所有 edge + charger + car（car 按自有节点处理；charger 作为 Fog 计算节点）；
  - `Edge` = source 的虚拟层（source 仍 pin 在 charger，charger 同时属于 Fog；Edge→Fog 视为常数 0 或把 source 直接视作 Fog 上的源）。
  - 这是对 SOO'21 “Edge 不计算”的偏离：我们把 charger 当 Fog，把 Edge 层折叠掉；需在论文/文档里明确。
- **源流与边割**：
  - 每个 source 的下游子图作为一条源流；若 DAG 有 join/共享节点，一个算子属于多条源流——SOO'21 允许复制，本文不允许；折叠策略见下。
  - 选择性/速率默认 1，或 `csel_x` 由 F_o 作数量级代理；`ρ_x` 用 `F_o`；`c_x` 用 `F_o`。
  - 边割枚举：小图全枚举，大图用最小割/采样；`CRU/NRU` 用 F_n / 派生带宽与跳数时延；`w_c=w_n=1`（SOO'21 默认）或按 `1−β/β` 映射，需固定并记录。
- **带宽约束**：派生 `B`/`B_max`；没有可靠带宽时**放宽** `B≤B_max`（把 B_max 设大），否则会因缺失数据误判不可行；在结果中标注“SOO'21 带宽约束被放宽”。
- **复制折叠**：
  - SOO'21 可能把同一算子放进多个 Fog 子图；本文只允许一个副本。规则建议：
    1. 若算子只属于一条源流：用该流的边割决定 Fog/Cloud；
    2. 若属于多条源流且决策一致：取该节点；
    3. 若冲突：放到 Cloud（保守、满足可达性），或按最大速率的源流优先；
    4. 折叠后检查 F/M/pin；不可行则 NA。
  - 这会系统性削弱 SOO'21 的复制收益，必须在对比里说明。
- **评分**：用 W；另报 RU/CRU/NRU/B 作为辅助。
- **忠实度**：中。保留“源流/边割/资源代价”的骨架，但丢失 Edge 不计算、子图复制、动态重调度。

**不能对齐的**：Edge 不计算、子图复制、源流冲突的复制语义、动态重调度。

---

### 3.4 NEMO'24

**他们的模型**：DAG `G={Ω,S,A,L}`，源/汇 pinned；节点只有总计算容量 `C_t`（已用 `C_u`、可用 `C_a`）；链接权重累计负载；决策是**复制因子 ρ + 副本放置**；目标最小化复制计划上所有算子对的时延（NCS 欧氏距离估计）；约束容量；聚类（轮廓系数）+ 弹簧松弛虚拟节点 + 容量惩罚最近邻；仅适用于可分解聚合函数（DAF，min/max/count/sum），副本数受源入度限制；支持增量重优化。

**与本文的关键差异**：

1. **适用算子**：NEMO'24 仅 DAF；本文是通用 DAG，生成器不标注算子语义。
2. **复制**：NEMO'24 的核心是复制 + 聚合树；本文单副本；评分 W 也没有复制维度。
3. **源数**：NEMO'24 的 `ρ≤in-degree(ω)`；本文 source 默认 1，单源时 NEMO 无法复制。
4. **资源**：NEMO'24 只有 `C_t`；本文 F/M（核/GiB），没有 `C_t`/链路权重。
5. **距离**：NEMO'24 用 NCS 欧氏坐标；本文用离散跳数。
6. **目标**：NEMO'24 最小化复制计划时延；本文 W。
7. **成本/机制**：NEMO'24 无 α/临时节点/支付。

**怎么补**：

- **若坚持通用 DAG**：**NEMO-GEN**：
  - 单副本；对每个算子，按“到上游最近 + 容量惩罚”选节点：`d'(n) = (F_o/F_a(n))·hops(n, 上游节点)`，容量不足惩罚；按拓扑序放置；输出单副本；评分 W。
  - 这保留 NEMO 的“容量惩罚最近邻”思想，但**不是** NEMO 的复制/聚合树；标注“简化”。
- **若要 NEMO-DAF**：
  - 在 graph 模板/执行图上增加 `operator kind=DAF`，并让 `sources>1`（至少 2 个源），构造可分解聚合子图（源→聚合→…→sink）；
  - 用跳数矩阵做 2D 嵌入（经典 MDS/弹簧）或直接用跳数做“伪坐标”（会破坏欧氏三角不等式，需标注近似）；
  - `C_t=F_n`（或 F/M 合成），`C_u` 由 F_o/入边负载累计；`C_r/C_a` 用 F/M 容量惩罚；
  - NEMO 输出可能含多个副本；本文单副本，**无法在不改变执行图的情况下公平评分**。可选：
    - 方案 A：把每个副本视为独立任务，复制后的 W 与原始算子数不同——改变了实例，不推荐直接比较；
    - 方案 B：折叠为单副本（取最大负载/最近副本），失去 NEMO 的复制收益；
    - 方案 C：为 NEMO 单独做一个“支持复制”的扩展实例，不与单副本 baseline 直接比 W，只作为附录。
  - 第一版建议只做 **NEMO-GEN**；DAF 版等执行图语义/多源/复制评分口径确定后再做。
- **忠实度**：NEMO-DAF 在 DAF/多源/复制评分对齐后可到中；通用 DAG 的 NEMO-GEN 低。

**不能对齐的**：DAF 语义、复制因子/聚合树、NCS 精度、单副本 W 与复制放置的评分口径。

---

### 3.5 CESP'20

**他们的模型**：IoT/MD/Cloud 三层；资源 `CPU_k`（100×核）、`Mem_k`、`V_k`；路径 `P` 带宽/时延；DAG + 选择性/压缩/到达率；参考 profiling 得 `Req_cpu/Req_mem`；决策 `x(j,l)≥0`（算子 j 在 l 的字节率）与 `f(i,k→j,l)`（流分配），同时编码放置与并行度；目标 `min ATT+C`（ATT 传输时间，C 部署成本）；约束 CPU/Mem/链路带宽/流守恒/源汇固定；CPLEX 精确。

**与本文的关键差异**：

1. **决策**：CESP'20 是连续字节率/并行度 + 流分配；本文是 0/1 单副本放置。
2. **层角色**：CESP'20 的 IoT/MD/Cloud 与本文 cloud/edge/charger/car 不是一一对应；CESP'20 的 IoT 也计算（弱），本文 charger 是稳定计算。
3. **输入**：CESP'20 需要速率/选择性/压缩/参考 profiling/路径集合/单价；本文只有 F/M、α、跳数。
4. **成本**：CESP'20 是 CPU/Mem/BW 公开单价；本文是节点 α（临时节点私有报价）。
5. **目标**：CESP'20 `ATT+C`；本文 W；CESP'20 的 β 是安全系数，不是本文的权重 β（同名不同义）。
6. **机制**：CESP'20 无临时节点/支付。

**怎么补**：

- **层映射（建议）**：`Cloud` = cloud；`MD` = edge + charger；`IoT` = car（临时节点，按自有节点处理）或 source 虚拟层；`V_k=1`；`CPU_k=F_n`、`Mem_k=M_n`。
- **速率/profiling 默认**：`AR_j=1`（或 F_o）、`S_j=0`、`C_j=1`、`ρ=1/outdeg`；`Req_cpu=F_o`、`Req_mem=M_o`；安全系数 1.1。
- **单价**：`C_cpu ∝ α`，`C_mem/C_bw` 设 0 或小常数；保证与 W 的 `c_n` 可比；在结果中说明。
- **路径集合**：用最短路径/前 k 条最短路径；`Lat=hop×δ`、`Bw=min(up/down)`。
- **求解与折叠**：
  - 用 HiGHS 解 CESP 的 MILP（x/f 连续；也可把 x 改成 0/1 以匹配本文单副本）；
  - 对每个算子取 `x(j,l)` 最大的节点作为唯一放置（或最大份额取整），再检查 F/M/pin；不可行则 NA；
  - 这会丢失 CESP'20 的并行度/连续负载；必须在对比里说明。
- **评分**：用 W；另报 ATT/C。
- **忠实度**：中。保留“成本+传输时间”的联合建模，但丢并行度/连续负载、真实 profiling/单价。

**不能对齐的**：连续并行度、流分配、真实参考 profiling/公开单价、路径集合的精确性。

---

## 4. 跨篇统一缺口与补法

| 缺口 | 影响 | 建议补法 | 是否改核心 |
|---|---|---|---|
| 链路带宽/时延 | Veith'18/Lambert'20/SOO'21/CESP'20 | 在 `SpecSheet/NodeSpec` 保留 `up_mbps/down_mbps`（当前 YAML 有、代码丢弃）；派生 `B=min(up_from,down_to)`、`lat=hop×δ`；非直连用最短路径瓶颈 | 否（放 `BaselineContext`） |
| 流速率/选择性/压缩/路由 | Veith'18/SOO'21/CESP'20 | 在 graph 模板加可选字段；默认 1/1/1/均匀；无数据时用 F_o 作数量级代理 | 否（baseline 适配层） |
| 算子语义/DAF | NEMO'24（SOO'21 的可复制性） | 在 `operator_specs`/graph 加 `kind`；默认 generic；NEMO'24-DAF 需显式标注 | 否（元数据） |
| 副本/并行度 | Lambert'20/NEMO'24/CESP'20 | 适配层 `collapseToPlacement`：取最大份额/负载/最近副本；冲突放 Cloud；折叠后 F/M/pin 校验 | 否（输出折叠） |
| 层角色映射 | SOO'21/CESP'20 | 固定映射表：Cloud=cloud；Fog/MD=edge+charger(+car)；Edge/IoT=source 虚拟层或 car；charger 的双重角色需说明 | 否 |
| 成本/单价 | SOO'21/CESP'20 | SOO'21 CRU/NRU 用容量/带宽折算；CESP'20 CPU 单价 ∝ α，Mem/BW 0 或小；所有 baseline 最终用 W 评分 | 否（评分统一） |
| 路径集合 | Veith'18/CESP'20 | 最短路径/前 k 条；带宽取瓶颈，时延取 hop×δ | 否 |
| 动态性 | SOO'21/NEMO'24 | 静态快照；不做时间维重调度 | 否（实验口径） |
| 精确求解规模 | Lambert'20/CESP'20 | 只在小实例跑精确；大实例用启发式/NA | 否 |

### 4.1 建议的适配层

```cpp
struct LinkMetrics { double bandwidth; double latency; };
struct FlowModel { double rate; double selectivity; double compression; std::vector<double> routing; };
enum class BaselineLayer { CLOUD, FOG, EDGE, IOT, MD };

struct BaselineContext {
    const PlacementInput& input;
    // 由 NodeSpec 的 up/down + hop 派生；非直连取最短路径瓶颈
    LinkMetrics link(NodeId from, NodeId to) const;
    double pathBandwidth(NodeId from, NodeId to) const;
    // 缺省值集中在这里，算法不各自硬编码
    FlowModel flow(OperatorId id) const;
    BaselineLayer layer(NodeId id) const;
};

struct BaselineSolution {
    Placement placement;                 // 单副本；必须覆盖所有算子
    // 可选：副本/连续份额，仅用于折叠与辅助指标
    std::vector<Replica> replicas;
    double nativeObjective;              // Veith'18 latency / Lambert'20 MST / SOO'21 RU / NEMO'24 latency / CESP'20 ATT+C
    std::string faithfulness;            // exact / adapted / simplified
};

// 折叠：Lambert'20 的 stage 副本、NEMO'24 的 ρ 副本、CESP'20 的 x(j,l)、SOO'21 的多 Fog 子图
Placement collapseToPlacement(const BaselineSolution&, const PlacementInput&);
```

- **不改**：`W`、`eval`、MGPA、ILP、`checkPlacement`、拓扑/生成器核心。
- **统一评分**：每个 baseline 输出放置后，`checkPlacement` + `placementScore`；非法/折叠失败 → `NA`。
- **辅助指标**：Veith'18 代理时延/平均跳数、Lambert'20 MST、SOO'21 RU/CRU/NRU/B、NEMO'24 ρ/时延、CESP'20 ATT/C；用于解释差异，不替代 W。
- **忠实度标签**：`exact`（罕见）、`adapted`（改了输入/折叠）、`simplified`（只保留思想）；结果表里必须标注。

### 4.2 一个重要的公平性说明

五篇都没有“临时节点私有成本 + 支付”。按你的决定，baseline/ILP 把临时节点当自有节点（真实 α、无支付）；它们的**决策**通常不包含 α（Veith'18/Lambert'20/NEMO'24 无成本，SOO'21 是资源代价，CESP'20 是公开单价），但**评分**统一用 W 的 α。这意味着：

- baseline 可能把任务放到昂贵的 stable 节点，W 分数低——这是“它们不建模成本”的真实结果，不应通过调参补偿；
- 也不应把 MGPA 的支付 `r_i` 混进 baseline 的分数；W 只用 α；
- CESP'20 的价格要映射到 α，否则它的“成本最优”与 W 的成本项不可比；建议 CPU 单价 ∝ α，Mem/BW 置 0/小常数，并固定。

---

## 5. 实现优先级建议

1. **先做适配层 + 输入补齐**：`up_mbps/down_mbps` 保留、`BaselineContext`、默认 flow/layer、折叠函数、忠实度字段。
2. **RTR-W、MST-Greedy、SOO**：工程量低/中，能覆盖时延、吞吐、资源代价三个视角。
3. **CESP**：复用 HiGHS，但需要 rates/prices/paths 与取整；工程量最大，放后面。
4. **NEMO-DAF**：只有在你愿意标注 DAF、增加多源、并接受复制评分口径时才做；否则 **NEMO-GEN** 或直接标 N/A。
5. **MST-Exact**：只有 `CHAIN` 小实例 + `r_i=1` 时有意义；否则用 MST-Greedy。

---

## 6. 需要你确认

1. **输入扩展**：允许在 `specs.yaml`/graph 模板里加可选的带宽、速率、选择性、压缩、DAF、多源字段，并集中给默认值吗？还是坚持当前最小模型，只做静态代理/简化版？
2. **NEMO'24**：你的执行图会标注 DAF + 多源吗？如果不标，NEMO 只能做 NEMO-GEN（低忠实度）或 N/A。
3. **副本/并行度**：Lambert'20/NEMO'24/CESP'20 的副本/连续解，允许“先内部产生、再折叠成单副本”吗？还是从一开始就强制单副本（Lambert'20/CESP'20 会退化）？
4. **层映射**：SOO'21/CESP'20 是否接受“Cloud=cloud；Fog/MD=edge+charger(+car)；Edge/IoT=source 虚拟层/car”的映射？charger 的双重角色（稳定计算 + source 宿主）需要明确。
5. **CESP'20 参数**：单价、速率、选择性、路径集合用哪组默认值？是否接受“CPU 单价 ∝ α，Mem/BW=0/小”以和 W 可比？
6. **忠实度**：你要“尽可能接近论文”的 5 个 adapted 版，还是“能跑、可解释”的简化版（RTR-W/MST-Greedy/SOO/NEMO-GEN/CESP）？前者需要更多输入与建模，后者更快。
7. **固定图模式**：baseline 对比用 `LAYERED`（通用，MST-Greedy 启发式）还是 `CHAIN`（Lambert'20 精确 CP 可行，但其他 baseline 失去 fork/join）？
