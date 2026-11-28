# CDL 负分量 / 超白值的可逆性分析

**范围**：OCIO 2.7（`task/180`，commit `22dd9c4`）中的 CDL 构建路径、CPU 渲染器、GPU/OSL 着色器、优化器替换与 v1/v2 配置差异。
**问题**：参考画面同时存在负分量与超白值时，经过 CDL 处理后，哪些颜色还能回到原场景；同一组 SOP+Sat 参数能否直接用于不同样式的往返。
**方法**：以源码为准描述运算域，用当前构建产物（`build-fb2-baseline/src/OpenColorIO/libOpenColorIO.so`，`OCIO_USE_SSE2=ON`，Release）做数值验证。下文所有带"实测"字样的数字都可复现（附录给出方法）。

---

## 0. 结论摘要

1. **参数本身与样式无关，但运算域与样式强相关。** slope/offset/power/saturation 四个数在四种内部样式（`CDL_V1_2_FWD`、`CDL_V1_2_REV`、`CDL_NO_CLAMP_FWD`、`CDL_NO_CLAMP_REV`）中的数值完全相同，差别只在于**钳位点的位置与数量**，以及幂运算对负底数的处理。
2. **只有 NO_CLAMP ↔ NO_CLAMP 能给出宽域精确往返。** 实测在 `[-1.5, 2.5]³` 上随机 200000 点，负值与超白值全部回到原值（误差 ~5e-5，来自快速幂，可用 `OPTIMIZATION_LOSSLESS` 降到 ~6e-7）。
3. **ASC（v1.2）样式本质上不可逆**：它的输出域被强行压到 `[0,1]`，因此**负的、超过 1.0 的场景值在数学上不可能被恢复**。实测在 `[-1.5,2.5]³` 上可恢复比例只有 **0.88%**；即使在 `[0,1]³` 上，也只有 **55.85%**（= 落在 SOP 前置钳位盒内的比例）。
4. **正向 ASC + 反向 NO_CLAMP（或反之）不是逆运算。** 混合样式没有任何一段能补偿另一段的钳位；实测案例 `x=(-0.2, 0.5, 1.4)` 经 ASC 正向 → NO_CLAMP 反向得到 `(-0.037, 0.500, 1.254)`，不是原值。
5. **恢复失败的第一个不可逆阶段永远是"钳位"，不是幂运算**（以取值域内的正常参数计）。幂只是把已丢失的信息用另一个函数再映射一次，看起来像"pow 造成的误差"，实际丢失点在它前面的 `clamp(a,0,1)`、后面的 `clamp(y,0,1)`，以及反向渲染器入口/出口的两次 `clamp`。
6. **有两处实现层面的不一致/静默降级需要在校验时特别注意**（详见 §8）：
   - 反向渲染器参数用 `1/max(v, 1e-2)`（`CDLOpCPU.cpp:18-23`），slope/power/saturation 小于 0.01 时反向乘数被**静默截断**；
   - `power == 1` 时优化器把 CDL 换成矩阵+Range（`CDLOpData.cpp:325-391`），其反向链与 CDL 渲染器反向链**钳位点数量不同**，同一组参数在 `power==1` 与 `power==1+1e-7` 下结果可相差 0.25。

---

## 1. 代码路径地图

| 环节 | 文件:行 | 作用 |
|---|---|---|
| 样式枚举 / 默认样式 | `include/OpenColorIO/OpenColorTypes.h:544-546` | `CDL_ASC`、`CDL_NO_CLAMP`，`CDL_TRANSFORM_DEFAULT = CDL_NO_CLAMP` |
| 样式 ⇄ 方向换算 | `src/OpenColorIO/ops/cdl/CDLOpData.cpp:84-119` | `ConvertStyle()`，反向 = 换样式枚举，**不重算参数** |
| 参数校验 | `src/OpenColorIO/ops/cdl/CDLOpData.cpp:268-286` | `slope >= 0`、`power > 0`、`sat >= 0`；**允许 0**，因此奇异值能通过校验 |
| v1 / v2 构建分叉 | `src/OpenColorIO/ops/cdl/CDLOp.cpp:200-264` | v1 走 `ScaleOffset→Exponent→Saturation` 旧链，**完全忽略 style**；v2 建 `CDLOp` |
| 反向渲染参数 | `src/OpenColorIO/ops/cdl/CDLOpCPU.cpp:61-103` | `1/max(s,1e-2)`、`-o`、`1/max(p,1e-2)`、`1/max(sat,1e-2)` |
| 正向 CPU 渲染 | `src/OpenColorIO/ops/cdl/CDLOpCPU.cpp:379-409`（标量）、`:348-377`（SSE） | slope→offset→clamp→pow→sat→clamp |
| 反向 CPU 渲染 | `src/OpenColorIO/ops/cdl/CDLOpCPU.cpp:443-474`（标量）、`:411-441`（SSE） | clamp→sat→clamp→pow→offset→slope→clamp |
| 负底数幂处理 | `src/OpenColorIO/ops/cdl/CDLOpCPU.cpp:252-258` | NO_CLAMP：`a<0` 时原样通过；NaN→0 |
| GPU/OSL 着色器 | `src/OpenColorIO/ops/cdl/CDLOpGPU.cpp:45-118` | 与 CPU 同序、同钳位；NO_CLAMP 用 `step/lerp` 实现负值直通 |
| 简化替换 | `src/OpenColorIO/ops/cdl/CDLOpData.cpp:325-391` | `power == 1` 时替换成 矩阵 + Range |
| 恒等替换 | `src/OpenColorIO/ops/cdl/CDLOpData.cpp:301-322` | 钳位样式 → `Range(0,1,0,1)`；非钳位 → 恒等矩阵 |
| 正反配对消除 | `src/OpenColorIO/OpOptimizers.cpp:26-62, 235-300` | fwd+rev 相邻即消除，用 `getIdentityReplacement()` 补语义 |
| 快速幂优化 | `include/OpenColorIO/OpenColorTypes.h:678, 714-716`；`src/OpenColorIO/CPUProcessor.cpp:134` | `OPTIMIZATION_FAST_LOG_EXP_POW` 在 `OPTIMIZATION_VERY_GOOD`/`DEFAULT` 中开启 |
| 文件格式样式持久化 | `src/OpenColorIO/fileformats/ctf/CTFTransform.cpp:947-952`；`src/OpenColorIO/fileformats/FileFormatCDL.cpp:216-283` | CTF/CLF 写 `style` 属性；`.cdl/.ccc/.cc` 无样式、无方向 |

---

## 2. 运算域：四种样式的正/反公式

记场景值为 `x=(x_r,x_g,x_b)`，调色结果为 `ŷ`。亮度权重 `w=(0.2126, 0.7152, 0.0722)`（`CDLOpCPU.cpp:183, 207`；着色器 `CDLOpGPU.cpp:38`）。

### 2.1 正向（两种样式共用前两段）

```
a_c   = s_c * x_c + o_c                                   (slope, offset)
b_c   = P_c(a_c)                                          (power)
        ASC      : clamp(a_c, 0, 1) ^ p_c
        NO_CLAMP : a_c                 若 a_c < 0
                   a_c ^ p_c          否则
l     = Σ_c w_c * b_c                                     (luma)
y_c   = l + σ * (b_c - l)                                 (saturation)
ŷ_c   = clamp(y_c, 0, 1)   ASC
        y_c               NO_CLAMP
```

### 2.2 反向（渲染参数已由 `Reciprocal` 预变换）

```
s'_c = 1/max(s_c, 1e-2),  o'_c = -o_c,  p'_c = 1/max(p_c, 1e-2),  σ' = 1/max(σ, 1e-2)

ASC      :  u = clamp(输入, 0, 1)                       // 入口钳位
            v = l' + σ'*(u - l')                        // l' = Σ w·u
            z = clamp(v, 0, 1) ^ p'                     // 幂前钳位（v 已在 [0,1] 时无作用）
            x' = clamp((z + o') * s', 0, 1)             // 出口钳位
NO_CLAMP :  v = l' + σ'*(u - l')
            z = v 若 v<0 否则 v^p'                      // 负底数直通
            x' = (z + o') * s'                          // 无任何钳位
```

> 注意：ASC 的幂步骤在 `ApplyPower<true>` 内先钳到 `[0,1]` 再 `powf`（`CDLOpCPU.cpp:243-248`），负底数直通规则只属于 NO_CLAMP 的 `ApplyPower<false>`（`:252-258`）。

### 2.3 两个矩阵代数事实（用于可逆性判定）

- **饱和度算子** `M(σ) = (1−σ)·1wᵀ + σ·I`，`det M(σ) = σ²`：
  - `σ = 0` 时秩 1，**奇异**（所有颜色塌缩到亮度灰）；
  - `σ ≠ 0` 时 `M(σ)⁻¹ = M(1/σ)` —— 所以代码用 `1/σ` 作为反向饱和度是精确的，`det = σ²` 也解释了为什么 `σ` 必须 > 0；
  - `0 ≤ σ ≤ 1` 时 `M(σ)` 是以 luma 为中心的**凸组合（收缩）**，`b∈[0,1]³ ⇒ y∈[0,1]³`；
  - `σ > 1` 时是**扩张**，会把 `[0,1]` 内的值推到区间外。
- **SOP + pow 段** `b = (s x + o)^p` 的解析逆为 `x = (b^{1/p} − o)/s`，这正是反向渲染器的执行顺序（pow → −offset → ÷slope）。顺序颠倒会得到不同结果（§7.3 实测）。

---

## 3. 斜率、偏移、幂、饱和度如何共同作用

四者不是可交换的四步，而是**两段带钳位的单调映射夹一个跨通道线性混合**：

1. **slope + offset 决定"前置钳位盒"**。逐通道成立 `a_c ∈ [0,1] ⇔ x_c ∈ [−o_c/s_c, (1−o_c)/s_c]`。
   对 ASC 来说这是**第一个不可逆点**：落在盒外的 x 在 `clamp` 处被压平，之后无论怎么反算都只能回到盒的边界，而不是原来的 x。
   - 盒本身就允许负数（`−o_c/s_c` 可为负）与超白（`(1−o_c)/s_c` 可 > 1），所以"负值/超白"并不天然不可逆，**是否可逆取决于盒边界，而不是符号**。
2. **power 只在盒内工作**。ASC 在盒外已经压平，pow 作用在常数 0 或 1 上，信息量为零；NO_CLAMP 对负底数**跳过幂运算，原样传递**（`CDLOpCPU.cpp:252-258`），这使负值既不被压缩也不被放大。
3. **saturation 是唯一的跨通道算子**，把单通道误差扩散到三通道，也把单通道的钳位损失扩散出去。它是"负值能否留在负域"的第二个关键：`σ<1` 会把负分量向 luma 拉（可能翻正），`σ>1` 会放大偏差。
4. **ASC 的第二个钳位点在后饱和**。`σ>1` 时即使 `x∈[0,1]³`、`a∈[0,1]³` 完全干净，`y` 仍可能出界：例如 identity SOP、`σ=1.2`、`x=(0,0.5,1)`，luma=0.4298，`y_r = −0.086`、`y_b = 1.114`，双双被钳掉（实测回读 `(0.073, 0.502, 0.907)`）。
5. 因此**信息损失的顺序是：前置钳位（slope/offset 决定） → 后饱和钳位（σ 决定） → 反向入口钳位 → 反向出口钳位**。幂运算本身在 `p>0` 时是 `R⁺` 上的双射，只要底数没被钳平就不丢信息。

---

## 4. 数值实验：可恢复集合

参数取 `slope=(1.35,1.10,0.71)`、`offset=(0.05,−0.23,0.11)`、`power=(0.93,0.81,1.27)`，`sat=1`（除注明外），`OPTIMIZATION_NONE` 以隔离优化器影响。

### 4.1 前置钳位盒（可恢复窗口）

| 通道 | `[−o/s, (1−o)/s]` | 与 `[0,1]` 的交 |
|---|---|---|
| R | `[−0.037037, 0.703704]` | 宽 0.7037 |
| G | `[ 0.209091, 1.118182]` | 宽 0.7909 |
| B | `[−0.154930, 1.253521]` | 宽 1.0000 |

若只考虑"盒内 + 场景值在 `[0,1]`"，ASC 在 `[0,1]³` 上的可恢复体积 = `0.7037 × 0.7909 × 1.0 = 55.6%`。

### 4.2 实测可恢复比例（200000 随机点，判据：往返误差 < 1e-4）

| 样式 | 定义域 | sat | 可恢复比例 |
|---|---|---|---|
| ASC | `[0,1]³` | 1.0 | **55.85%** |
| ASC | `[0,1]³` | 0.8 | 55.85% |
| ASC | `[0,1]³` | 1.2 | 47.75% |
| ASC | `[−1.5,2.5]³` | 1.0 | **0.88%** |
| ASC | `[−1.5,2.5]³` | 1.2 | 0.73% |
| NO_CLAMP | `[−1.5,2.5]³` | 1.0 / 0.8 / 1.2 | **100.00%** |

> `sat<1` 与 `sat=1` 比例相同，验证了 §2.3 的"收缩不越界"结论；`sat>1` 的下降来自后饱和钳位。

### 4.3 逐阶段追踪（ASC，同一组参数）

| 输入 x | `a = s·x+o` | 前置钳位 | 正向输出 | 反向输出 | 失败阶段 |
|---|---|---|---|---|---|
| `(0.500, 0.500, 0.400)` | `(0.725, 0.320, 0.394)` | 不触发 | `(0.7415, 0.3974, 0.3064)` | `(0.500, 0.500, 0.400)` | 无（可恢复） |
| `(−0.020, 0.500, 0.500)` | `(0.023, 0.320, 0.465)` | 不触发 | `(0.0300, 0.3974, 0.3782)` | `(0.000, 0.500, 0.500)` | **反向出口钳位**（负值被压到 0） |
| `(0.500, 0.500, 1.200)` | `(0.725, 0.320, 0.962)` | 不触发 | `(0.7415, 0.3974, 0.9520)` | `(0.500, 0.500, 1.000)` | **反向出口钳位**（超白 1.2 被压到 1.0） |
| `(0.800, 0.500, 0.500)` | `(1.130, 0.320, 0.465)` | **R 触发** | `(1.0000, 0.3974, 0.3782)` | `(0.7037, 0.500, 0.500)` | **正向前置钳位** |
| `(−0.200, 0.500, 1.400)` | `(−0.220, 0.320, 1.104)` | **R、B 触发** | `(0.0000, 0.3974, 1.0000)` | `(0.000, 0.500, 1.000)` | **正向前置钳位** |

对照 NO_CLAMP：上表任意一行都能回到原值（误差 < 5e-5）。例如 `(−0.02,0.5,0.5) → (0.0300,0.3974,0.3782) → (−0.0200,0.5000,0.5000)`；`(0.5,0.5,1.2) → … → (0.5000,0.5000,1.2000)`。

### 4.4 大数值域下的精度

| 输入 | NO_CLAMP 往返误差 |
|---|---|
| `x=100`（超白） | 2.2e-3 |
| `x=−50`（负值） | 0（float 精确） |
| `x=±1e-4` | ~6e-7 |
| `(0.5,0.5,0.5)` 常规 | ~4e-5（默认快速幂）／5.8e-7（`OPTIMIZATION_LOSSLESS`） |

---

## 5. 可逆条件（解析）

### 5.1 NO_CLAMP（正向 + 反向，参数相同，方向相反）

**宽域精确可逆**，条件：

1. `s_c > 0`、`p_c > 0`、`σ > 0`（`det M = σ² ≠ 0`）；
2. 上述四个值都 `≥ 1e-2`，即 `Reciprocal` 的下限未生效；
3. 输入为有限值（NaN 在钳位与幂路径都被映射为 0，`CDLOpCPU.cpp:225, 255`；±Inf 无钳位时会传播为 Inf/NaN）；
4. 反向必须由 `style`（或 `CDLTransform::setDirection`）切换得到，**不得手工取倒数**。

满足时 `R(F(x)) = x` 对所有 `x∈R³` 成立（float 舍入除外）。负底数的"直通"分支在正反两向**按同一符号判据触发**，因为反向的饱和度先于幂运算、且符号与正向幂运算输入一致，所以该分支不会破坏逆关系（实测 200000 随机点 0 例失败）。

### 5.2 ASC（正向 + 反向）

**仅在受限子集上可逆**。`x` 可恢复 ⟺

1. `x ∈ [0,1]³`（反向出口钳位保证输出恒在 `[0,1]`，这是硬约束）；
2. `a_c = s_c x_c + o_c ∈ [0,1]` 对所有 c（前置钳位不触发）；
3. `y = M(σ)(a^p) ∈ [0,1]³`（后饱和钳位不触发）：
   - `0 < σ ≤ 1` 时由收缩性自动满足；
   - `σ > 1` 时是**额外约束**，实测把可恢复比例从 55.8% 降到 47.8%（σ=1.2）、33.7%（σ=1.5，解析计算）；
4. 反向入口/前置钳位不触发：`0<σ≤1` 时由 2、3 自动满足（`M(1/σ)` 的扩张正好回到 `b∈[0,1]`）。

等价的经验判据：**ASC 可恢复集合 ⊆ `[0,1]³ ∩ 前置钳位盒`**，因此负分量与超白值**永远不可恢复**。

### 5.3 奇异参数

| 参数 | `power == 1`（矩阵路径） | `power ≠ 1`（CDL 渲染器路径） |
|---|---|---|
| `slope=0` | 反向构建抛 `Singular Matrix can't be inverted` | **不抛**，反向乘数被静默取 `1/1e-2 = 100`，回读 `0.0`（应为 1.0） |
| `sat=0` | 反向构建抛 `Singular Matrix can't be inverted` | **不抛**，反向饱和度取 100，回读 `(0.562,…)`（原值 `(0.3,0.6,0.9)`） |
| `power=0.005` | — | 反向指数取 100（应 200），回读 `0.707`（应为 0.5） |

`CDLOpData::validate()` 的阈值是 `slope >= 0`、`power > 0`、`sat >= 0`（`CDLOpData.cpp:268-286`），所以这些奇异值**能合法进入配置**，问题推迟到渲染或优化阶段才暴露。

---

## 6. 同一组参数能否直接跨样式往返

### 6.1 参数层面：可以，而且必须原样传递

`CDLTransform::setDirection()` / `CDLOpData::ConvertStyle()` 只切换样式枚举，不修改参数（`CDLTransform.cpp:136-139, 181-185`；`CDLOpData.cpp:84-119`）。反向渲染参数由 `RenderParams::update()` 在内部按 `1/max(v,1e-2)`、`−o` 变换（`CDLOpCPU.cpp:76-102`）。
**手工取倒数再送进正向 op 是错的**，因为算子不满足 `M₃M₂M₁` 与逐项取逆的交换性：

| 做法 | 场景 `(0.3, 0.5, 0.7)` → 调色后 → 回读 |
|---|---|
| 同样式 + `TRANSFORM_DIR_INVERSE` | `(0.30000, 0.50000, 0.70000)` ✅ |
| 把 `1/s, −o, 1/p, 1/σ` 送进**正向** ASC | `(0.21879, 0.53905, 0.72302)` ❌ |

### 6.2 样层面：只有同样式往返成立

| 正向样式 | 反向样式 | 结果 | 依据 |
|---|---|---|---|
| NO_CLAMP | NO_CLAMP | **宽域精确 ≈ 逆** | 实测 100%（`[-1.5,2.5]³`） |
| ASC | ASC | 仅 `[0,1]³ ∩ 盒` 内可逆 | 实测 55.85% / 0.88% |
| ASC | NO_CLAMP | 否 | 正向钳位已丢信息；`(−0.2,0.5,1.4)` 回读 `(−0.037,0.500,1.254)` |
| NO_CLAMP | ASC | 否 | 反向入口把 graded 值钳到 `[0,1]`、出口再把场景负值钳到 0 |
| v1 任意 | v1 任意 | 视值域，且**与上表都不同** | v1 构建忽略 style（§7.4） |

### 6.3 反向样式混用时"损失来自哪一段"

- **ASC 正向 → NO_CLAMP 反向**：信息丢在正向的 `clamp(a,0,1)` 与 `clamp(y,0,1)`；反向虽然不再钳位，也只能把已经压平的值原样搬回。
- **NO_CLAMP 正向 → ASC 反向**：信息丢在反向入口的 `clamp(input,0,1)`（超白分级值被压到 1）与出口 `clamp(x',0,1)`（负场景值被压到 0）。实测 `x=(-0.02,0.5,0.5)`：NO_CLAMP 正向无损得到 `(0.030,0.397,0.378)`，ASC 反向回读 `(0,0.5,0.5)`。

---

## 7. 优化器与构建路径造成的附加差异

这些不是 CDL 数学定义的一部分，但会改变实际结果，属于"实现行为"，需要与"规格保证"分开看。

### 7.1 `power == 1` 触发简化，反向链钳位点变少（实测差异最大 0.25）

`CDLOpData::getSimplerReplacement()`（`CDLOpData.cpp:325-391`）在 `power` 恰为 1 时把 CDL 换成 `[matSO, Range]`（+ sat 矩阵 ± Range）；反向则把该串整体 `std::reverse`（`:388-390`）。于是：

- 渲染器反向 ASC（`CDLOpCPU.cpp:443-474`）：`clamp(in) → sat → clamp → pow → offset → slope → clamp`，**3 次钳位**；
- 简化链反向 ASC：`Range → sat → Range → matSO`，**2 次钳位**（少了出口钳位）。

实测（同一组参数、同一方向）：

| 输入 | `OPTIMIZATION_NONE`（渲染器） | `OPTIMIZATION_DEFAULT`（简化） |
|---|---|---|
| `x=(0,0,0)` | `(0.000000, 0.209091, 0.000000)` | `(−0.037037, 0.209091, −0.154930)` |
| `x=(0.9,0.9,0.9)` | `(0.629630, 1.000000, 1.000000)` | `(0.629630, 1.027273, 1.112676)` |

`power=(0.93,0.81,1.27)` 时两条路径差异 ~1e-5（只是快速幂），`power=(1,1,1)` 时差异跳到 **2.5e-1**。也就是说：**`power` 是否为数学上的 1，会切换实现路径并改变钳位语义**，进而改变反向输出域（简化路径会产出 `[0,1]` 之外的值）。

### 7.2 正反配对消除：ASC 的 fwd+rev 对不等于恒等

优化器遇到相邻的 CDL 正反样式对直接消除，并用 `getIdentityReplacement()` 补语义（`OpOptimizers.cpp:235-300`；`CDLOpData.cpp:301-322`）。钳位样式的替换是 `Range(0,1,0,1)`，非钳位是恒等矩阵。因此：

| 单个 Processor 内 `Fwd + Rev` | 结果（输入 `x=(0.9,0.5,0.5)`） |
|---|---|
| ASC（`power≠1`） | `(0.90000, 0.50000, 0.50000)`（被替换为 Range，**比逐级计算少丢信息**） |
| ASC（`power≠1`，`OPTIMIZATION_NONE`） | `(0.70370, 0.50000, 0.50000)`（真实逐级结果） |
| NO_CLAMP | `(0.90000, 0.50000, 0.50000)`（真恒等） |

即：**同一个 ASC 正反操作，拆成两个 Processor 串行与放在一个 Processor 里，结果不同**。这是"优化器保证的是 `Range` 语义，不是逐级渲染语义"。

### 7.3 同一样式、不同方向时 `isInverse` 的判定

`CDLOpData::isInverse()` 比较完整的 `CDLOpData`（含 style、参数、sat）。所以 `ASC_FWD` 与 `ASC_REV` 同参数互为逆（会被消除），而 `ASC_FWD` 与 `NO_CLAMP_REV` 不互为逆（保留两段），这正是 §6.2 混合样式保留损失的原因。

### 7.4 v1 配置与 v2 配置不是同一套语义

`BuildCDLOp()` 在 `config.getMajorVersion() == 1` 时走旧链（`CDLOp.cpp:205-258`），**完全不读取 style**，并且：

- 幂运算只做 `powf(max(0,x), p)`（`ExponentOp.cpp:126-129`）——**只在 0 处钳位，不在 1 处钳位**；
- 饱和度用 3×3 矩阵，不做后钳位；
- 反向顺序是 `sat⁻¹ → pow⁻¹ → (scale,offset)⁻¹`。

实测同样参数、同样 style 标记：

| 配置 | ASC 正向 `x=(1.25,1.5,1.75)` | ASC 正向 `x=(-0.2,0.5,1.4)` |
|---|---|---|
| v1 | `(1.6716, 1.3285, 1.4674)`（超白保留） | `(0, 0.3974, 1.1339)` |
| v2 | `(1.0000, 1.0000, 1.0000)`（钳到 1） | `(0, 0.3974, 1.0000)` |

因此"同一组参数能否跨样式"在 v1 下退化为"样式参数被忽略"，跨 v1/v2 比较会出现系统性差异。

### 7.5 序列化会丢掉样式与方向

| 目标格式 | 是否保留 style / direction | 实测 |
|---|---|---|
| CTF / CLF | 是（写 `style="Fwd/Rev/FwdNoClamp/RevNoClamp"`，`CTFTransform.cpp:947-952`） | 四种样式写读一致 |
| `.cdl` / `.ccc` / `.cc` | **否**（ASC CDL XML 无 style、无 direction） | ASC 反向写读后变成 **NO_CLAMP 正向**；NO_CLAMP 反向写读后变成 NO_CLAMP 正向 |

实测：`ASC rev` 写 `.cc` 再读回，`x=(-0.2,0.5,1.4)` 的结果从 `(0, 0.5954, 1.0000)` 变成 `(-0.2200, 0.3974, 1.1339)`。
另：`FileTransform::getCDLStyle()` 默认是 `CDL_TRANSFORM_DEFAULT`（= `CDL_NO_CLAMP`，`FileTransform.cpp:46`），而 `.cdl` 解析出的 `CDLTransform` 也是 `CDL_NO_CLAMP`（实测 `getStyle()==1`）。**"负值/超白是否需要钳位"由导入侧的默认样式决定，而不是由参数决定。**

---

## 8. 失败阶段的归因表

| 观测现象 | 实际丢失阶段 | 代码位置 |
|---|---|---|
| 负场景值经过 ASC 往返后变成 0，其他通道完好 | **反向出口 `clamp(x',0,1)`** | `CDLOpCPU.cpp:462`（标量）/ `:432`（SSE）/ `CDLOpGPU.cpp:114` |
| 超白场景值（>1）无法恢复 | **反向出口钳位**；若 graded 值也 >1，则先丢在 **反向入口钳位** | `CDLOpCPU.cpp:455, 462` |
| 某通道 `s·x+o` 越过 0 或 1 后颜色"粘"在盒边界 | **正向前置 `clamp(a,0,1)`** | `CDLOpCPU.cpp:145`（模板）/ `:245` |
| `σ>1` 时 `[0,1]` 内的输入也回不来，且误差扩散到三个通道 | **正向后饱和 `clamp(y,0,1)`**，并经饱和度矩阵扩散 | `CDLOpCPU.cpp:400` |
| `sat`、`slope`、`power` < 0.01 时反向结果偏小/偏大 | **`Reciprocal` 的 1e-2 下限**，与钳位无关 | `CDLOpCPU.cpp:18-23, 79-89` |
| 拆成两个 Processor 与合成一个 Processor 结果不同 | **优化器配对消除 / 简化替换** | `OpOptimizers.cpp:235-300`；`CDLOpData.cpp:301-322, 325-391` |
| 反向构建直接抛 `Singular Matrix can't be inverted` | **简化路径的矩阵奇异**：`power==1` 时 CDL 被换成带 `TRANSFORM_DIR_INVERSE` 的矩阵（`CDLOpData.cpp:350-356`），该矩阵在 `slope` 或 `sat` 为 0 时不可逆 | `CDLOpData.cpp:325-391` → `MatrixOpData::finalize()` |
| NaN 变 0、Inf 传播为 NaN | **钳位/幂的 NaN 规整** | `MathUtils.h:64`；`CDLOpCPU.cpp:225, 255` |

结论：**用"pow 误差"解释颜色回不去是错的**。只要 `a` 还在盒内、`y` 还在 `[0,1]`，`p` 与 `1/p` 互为逆，误差量级只有 1e-5；真正丢失信息的是四处 `clamp` 与 1e-2 下限。

---

## 9. 实现保证 vs 接入建议

### 9.1 实现保证（有代码依据、可用测试复现）

1. **四种样式的算子顺序与钳位位置是固定的**（§2.1/2.2，`CDLOpCPU.cpp:348-474`，GPU 同构 `CDLOpGPU.cpp:45-118`）。CPU 标量、CPU SSE、GPU/OSL 三条实现共用同一 `RenderParams`（`CDLOpCPU.h:22-56`），差别仅在快速幂精度（~1e-5）与 NaN 处理。
2. **ASC 的输出恒在 `[0,1]`**：渲染器、着色器、恒等替换（`Range`）三处一致。
3. **NO_CLAMP 对负底数跳过幂运算、原样传递**，因此负值不会被幂函数改写。
4. **反向参数由 `1/max(v,1e-2)` 生成**，且 `offset` 取负、`saturation` 取倒数；不会因为参数为 0 抛异常（渲染器路径）。
5. **`power == 1` 的 CDL 会被替换成矩阵（+Range）**；这一替换在默认优化下开启（`OPTIMIZATION_SIMPLIFY_OPS` ∈ `OPTIMIZATION_DEFAULT`）。
6. **正反 CDL 对会被消除**，钳位样式替换为 `Range(0,1,0,1)`。
7. **v1 配置忽略 `CDLStyle`**；v1 的幂只在 0 处钳位。
8. **`.cdl/.ccc/.cc` 不能表达 style 与 direction**；CTF/CLF 可以。
9. **默认开启快速幂**，往返误差 ~4e-5（`OPTIMIZATION_LOSSLESS` 下 ~6e-7）。

### 9.2 接入建议（工程判断，不是库的契约）

1. **参考画面含负值/超白且需要回读原场景时，正向与反向都用 `CDL_NO_CLAMP`**，并保持参数完全一致、用方向/样式切换取逆，不要手工取倒数。
2. **不要用 ASC 做往返**。若展示链路必须用 ASC（例如交付给遵循 ASC v1.2 的下游），请把"能回到原场景的颜色"明确限定为 `[0,1]³ ∩ 前置钳位盒`，并在质检里按 §5.2 的四个条件预筛；负值与 >1 的值直接判为不可恢复，不要归因于精度。
3. **不要混用样式做往返**：`ASC→NO_CLAMP` 或 `NO_CLAMP→ASC` 都不能还原；如果上游已用 ASC 生成 graded 素材，下游反推只能得到钳位后的边界值。
4. **校验/比对时必须固定配置主版本与优化标志**。同一组参数在 v1 与 v2、`power==1` 与 `power≠1`、单 Processor 与双 Processor 下结果都不同（§7.1、§7.2、§7.4）。建议往返测试统一用 `OPTIMIZATION_NONE` 或 `OPTIMIZATION_LOSSLESS` 以获得可重复的逐级语义。
5. **避免 `slope/power/saturation < 0.01`**：反向乘数会被静默截断到 100，往返误差可达 2 倍（`slope=0.005` 回读 `0.5` 而非 `1.0`）。若业务确实需要，请把 `power` 设为 1 走矩阵路径，或接受误差并记录。
6. **`slope=0`、`sat=0` 视为非法**：`validate()` 允许它们（`slope>=0`、`sat>=0`），`power==1` 时反向构建会抛异常，`power≠1` 时静默给出错误结果。接入侧应在写入配置前自行拦截。
7. **样式必须落到 CTF/CLF**：用 `.cdl/.ccc/.cc` 传递会把 ASC 或反向样式**静默降级为 NO_CLAMP 正向**。如果交付格式只能是 ASC CDL XML，请把样式与方向约定在管线元数据里显式携带。
8. **NaN/Inf 在入口就清洗**：钳位路径把 NaN 变 0，NO_CLAMP 的幂路径也把 NaN 变 0（`CDLOpCPU.cpp:255`），这会制造"合法但错误"的像素；±Inf 在 NO_CLAMP 下会传播。
9. **GPU 与 CPU 的差异只在 NaN/快速幂**，不要用它解释大范围的颜色不回原值；大范围差异一定来自钳位或样式混用。

### 9.3 一句话判定

> 对"带负分量和超白值的参考画面"，**只有 `CDL_NO_CLAMP` 的"正向 + 反向（同参数、同样式）"这唯一组合能把这部分颜色完整带回原场景**；ASC 样式的可恢复集合被硬性限制在 `[0,1]³ ∩ 前置钳位盒` 内，且 `σ>1` 时还要再收缩；跨样式混用与手工取倒数都不成立。失败点按出现顺序是：前置钳位 → 后饱和钳位 → 反向入口钳位 → 反向出口钳位，幂运算本身不是原因。

---

## 附录 A：复现方法

以下程序针对 `build-fb2-baseline` 的产物编译运行（`OCIO_USE_SSE2=ON`）：

```bash
g++ -std=c++17 -O2 -I include -I build-fb2-baseline/include \
    -I build-fb2-baseline/include/OpenColorIO probe.cpp -o probe \
    -L build-fb2-baseline/src/OpenColorIO -lOpenColorIO \
    -Wl,-rpath,$PWD/build-fb2-baseline/src/OpenColorIO
```

关键探针骨架：

```cpp
static OCIO::ConstCPUProcessorRcPtr mk(OCIO::CDLStyle st, OCIO::TransformDirection d,
                                       const double* s, const double* o,
                                       const double* p, double sat,
                                       OCIO::OptimizationFlags f) {
    auto t = OCIO::CDLTransform::Create();
    t->setStyle(st); t->setDirection(d);
    t->setSlope(s); t->setOffset(o); t->setPower(p); t->setSat(sat);
    auto c = OCIO::Config::Create();           // 默认 major version 2
    auto pr = c->getProcessor(t);
    return f == OCIO::OPTIMIZATION_DEFAULT
         ? pr->getDefaultCPUProcessor()
         : pr->getOptimizedCPUProcessor(OCIO::BIT_DEPTH_F32, OCIO::BIT_DEPTH_F32, f);
}
// 往返：F->applyRGBA(x); R->applyRGBA(x); 统计 max|Δ| < 1e-4 的比例
// 注意：ASC 反向构建在 slope=0/sat=0 且 power==1 时会抛 "Singular Matrix can't be inverted"
```

- 单样式正反比对：两套 `mk()`，一正一反，同一 `(s,o,p,sat)`。
- 跨样式比对：正向用 `CDL_ASC`、反向用 `CDL_NO_CLAMP`（及反向组合）。
- 优化器语义：把正反两个 `CDLTransform` 放进同一个 `GroupTransform`，分别用 `getDefaultCPUProcessor()` 与 `getOptimizedCPUProcessor(..., OPTIMIZATION_NONE)`。
- 序列化：`GroupTransform::write(config, "ColorCorrection", os)` / `"Academy/ASC Common LUT Format"`，再用 `FileTransform` 读回比对。
- 解析式可恢复判据：`x∈[0,1]³`、`s·x+o∈[0,1]³`、`M(σ)(a^p)∈[0,1]³`，与实测比例吻合（55.6% / 47.5% / 33.7%）。

## 附录 B：与现有测试的关系

`tests/cpu/ops/cdl/CDLOp_tests.cpp` 的 `apply_clamp_*` / `apply_noclamp_*` 用例覆盖了各样式在 `(-∞, +∞)` 区间上的单次正向/反向输出，但没有覆盖：

- **往返**（`apply_*` 后接反向）的可恢复集合；
- `power == 1` 时渲染器路径与简化路径的一致性；
- `slope/power/sat < 1e-2` 时 `Reciprocal` 下限的影响；
- 单 Processor 内正反对消除后与逐级渲染的差异。

本次报告中的第 7.1、7.2、5.3 节即属于这些未覆盖区间，可作为补测候选。
