# Range 反向变换与高光恢复分析

> 分析对象：OpenColorIO（当前分支 `task/178`，基线提交 `22dd9c4`）中的 `RangeTransform` / `RangeOp`。
> 结论全部对应到本仓库源码，并由脚本 `.range-analysis-scratch/verify.py`（`python3 -I` 可复算）验证。
>
> 背景链路（典型监看链）：
>
> ```
> 场景线性像素 ──Range(正向: 素材范围→显示范围)──> 显示空间调色(增益/风格化)
>             ──Range(反向: 显示范围→素材范围)──> 写回场景空间
> ```

---

## 1. 实际代码路径（从 Transform 到逐像素）

| 阶段 | 源码位置 | 关键行为 |
|---|---|---|
| 公开 API | `include/OpenColorIO/OpenColorTransforms.h:2080-2098` | Range = 仿射（scale & offset）+ 对 RGB 三通道的 min/max 钳位；alpha 不参与。注释明确：`noClamp` 风格在 processor 层变成 **MatrixOp** |
| 风格分支 | `src/OpenColorIO/ops/range/RangeOp.cpp:263-281`（`BuildRangeOp`） | `RANGE_CLAMP` → `CreateRangeOp`；`RANGE_NO_CLAMP` → `data.convertToMatrix()` 走纯矩阵 |
| 边界校验 | `src/OpenColorIO/ops/range/RangeOpData.cpp:187-262`（`validate`） | 缺失的边界用 **NaN** 表示“该端不钳位”（`EmptyValue()`，同文件 182-185 行）；单侧钳位强制 in==out；禁止极性反转 |
| 仿射系数 | `RangeOpData.cpp:445-478`（`fillScaleOffset`） | 从四个边界算 `m_scale`、`m_offset`；单侧钳位时强制 `scale=1, offset=0` |
| 反向方向 | `RangeOpData.cpp:555-575`（`getAsForward`）、`RangeOp.cpp:176-183`（`finalize`） | **反向不是“反函数”，而是交换 in/out 后重新构造的一个正向 Range**，钳位重新生效 |
| CPU 逐像素 | `src/OpenColorIO/ops/range/RangeOpCPU.cpp:83-172` | 四个 Renderer，全部以 **float32** 保存常量并逐通道处理，alpha 直通 |
| GPU 着色器 | `src/OpenColorIO/ops/range/RangeOpGPU.cpp:15-82` | 先乘加（仅当 `scales()`），再 `max(lower, x)`、`min(upper, x)`，数学与 CPU 一致 |
| 钳位原语 | `src/OpenColorIO/MathUtils.h:58-67`（`Clamp`） | `min(max(lo, a), hi)`；**NaN 落到下界**，±Inf 落到对应边界 |

CPU 端四个 Renderer 的选择逻辑（`RangeOpCPU.cpp:175-198`，`GetRangeRenderer`）：

- `minIsEmpty()`（只有上界）→ `RangeMaxRenderer`：`out = min(upper, in)`（151-172 行）
- `maxIsEmpty()`（只有下界）→ `RangeMinRenderer`：`out = max(lower, in)`（128-149 行）
- 双侧且 `!scales()`（scale=1、offset=0，纯钳位）→ `RangeMinMaxRenderer`：`Clamp(in, lo, hi)`（105-126 行）
- 双侧且有缩放/偏移 → `RangeScaleMinMaxRenderer`：先 `in*scale+offset` 再 `Clamp`（83-103 行）

---

## 2. 正向颜色关系（公式推导）

设正向 Range 的四个边界为

```
a = minIn,  b = maxIn,  c = minOut,  d = maxOut
```

`fillScaleOffset`（`RangeOpData.cpp:468-475`）计算：

```
s = (d - c) / (b - a)                  # m_scale
o = c - s·a                            # m_offset
```

即把注释中的 `out = (in - minIn)·scale + minOut` 改写成 `out = in·scale + offset`。

正向逐通道函数（`RangeScaleMinMaxRenderer::apply`，float32 路径）：

```
                ┌ c,                 x < a
F(x) = clamp(s·x + o, c, d) =        ├ s·x + o,  a ≤ x ≤ b
                └ d,                 x > b
```

- 端点恰好映射：`F(a)=c`，`F(b)=d`。
- 单侧钳位时（`fillScaleOffset` 454-465 行）：`s=1, o=0`，Range 退化为单纯的 `max(c,·)` 或 `min(d,·)`。
- 特殊值（测试 `tests/cpu/ops/range/RangeOpCPU_tests.cpp:38-110` 锁定）：NaN→`c`；+Inf→`d`；−Inf→`c`；alpha 通道原样拷贝。
- GPU 路径仅在 `scales()` 为真时发射乘加，然后无条件发射 min/max，函数完全相同（`RangeOpGPU.cpp:29-75`）。

**关键性质：`F` 在 `[a,b]` 上是线性双射，但在整个实数轴上是多对一的**——所有 `x ≥ b` 的高光被压成同一个值 `d`，所有 `x ≤ a` 的暗部被压成同一个值 `c`。

---

## 3. 反向颜色关系（“反送回场景空间”到底做了什么）

`RangeOp::finalize()` 对反向方向调用 `getAsForward()`（`RangeOpData.cpp:555-575`），其实现只有一件事：**交换两组边界**

```
反向 Range  =  Range(minIn=c, maxIn=d, minOut=a, maxOut=b)   # 仍是一个正向 Range
```

因此反向系数与逐像素函数为：

```
s⁻¹ = (b - a) / (d - c) = 1/s
o⁻¹ = a - s⁻¹·c = -o/s

                ┌ a,                        y < c
G(y) = clamp(s⁻¹·y + o⁻¹, a, b) =           ├ s⁻¹·y + o⁻¹,  c ≤ y ≤ d
                └ b,                        y > d
```

注意三件事，它们决定了高光能否恢复：

1. **钳位没有被“反掉”，而是换了一组边界继续钳位。** `RangeOp::isInverse` 直接返回 `false`，并在注释里写明原因：*“A clamp cannot be undone”*（`RangeOp.cpp:91-98`）。
2. 只有中间段 `c < y < d` 走真正的仿射反函数；`G` 的输出值域被封闭在 `[a,b]`。
3. 单侧 Range 的反向就是它自己（交换后边界不变，`s=1,o=0`），即 `G = F`，再做一遍只会再次钳位，不可能“放开”上一次的钳位。

数值验证（Case A，`a=0, b=1.5, c=0, d=1`，即监看链常见的 `[0,1.5]→[0,1]`）：

| 场景输入 x | 正向 F(x) | 反向 G(F(x)) | 说明 |
|---|---|---|---|
| 1.0 | 0.6666667 | 1.0000000 | 域内可逆（float32 误差内） |
| 1.4999999 | 0.9999999 | 1.4999988 | 域内，仅舍入误差 |
| **1.5** | 1.0 | **1.5** | 边界点，恰好可逆 |
| **2.0** | 1.0 | **1.5** | 原始 2.0 永久丢失，返回边界 |
| **4.0** | 1.0 | **1.5** | 与 2.0、1.5 不可区分 |
| +Inf | 1.0 | 1.5 | Inf 被有限化 |
| NaN | 0.0 | 0.0 | NaN 被下界吸收 |

---

## 4. 可恢复区间与不可恢复信息的来源

### 4.1 可恢复区间（严格按代码推导）

以反向 Range 的输入（显示空间值 `y`）表述：

| 显示值 y 落在 | 反向输出 G(y) | 信息状态 |
|---|---|---|
| `y ∈ (c, d)` | `a + (y−c)·(b−a)/(d−c)`，唯一 | **可恢复**：对应唯一的场景值 `x ∈ (a,b)` |
| `y = d` | 恒等于 `b` | **边界确定但前驱不唯一**：原场景值可以是 `b` 也可以是任何 `>b` 的值 |
| `y = c` | 恒等于 `a` | 同上，暗部端 |
| `y > d`（调色把显示值推过上限） | 仍等于 `b`（反向 Renderer 的上钳位） | 不可恢复 |
| `y < c` | 仍等于 `a`（反向 Renderer 的下钳位） | 不可恢复 |

以场景值表述：**严格可恢复的场景区间是 `[a, b]`**（端点本身可精确往返，内部点受 float32 舍入影响，实测最大往返误差约 `1.8e-7`，见 Case E）；`(b, +∞)` 的全部高光与 `(−∞, a)` 的全部暗部在正向一步就已坍缩，反向只能给出边界值。

### 4.2 不可恢复信息的四个来源（均有源码出处）

1. **正向钳位的多对一坍缩（信息论意义上的丢失，主因）。**
   `RangeScaleMinMaxRenderer` 的 `Clamp(t, c, d)`（`RangeOpCPU.cpp:95-97`）把整个 `[b, +∞)` 映射到单点 `d`。Case F 实测：`x ∈ {1.5, 1.6, 2, 10, +Inf}` 的正向输出集合只有 `{1.0}`。这一步之后，区分这些高光所需的信息已不在像素流中，任何确定性后处理都无法还原。
2. **反向变换自身的二次钳位。**
   `getAsForward()` 产出的仍是带钳位的 Range，显示空间调色若把 `y` 推到 `d` 以上（常见于提亮高光、增益 >1），`G` 的上钳位把它重新压回 `b`，而不是外推回更大的场景值。
3. **特殊浮点被有限化。**
   `Clamp`（`MathUtils.h:64-67`）使 NaN→`c`、±Inf→`c/d`。正负 Inf 承载的“超出量程”标记在第一次 Range 后即消失，反向得到的是普通有限数 `a/b`，链路下游无从知道它曾经是 Inf。
4. **float32 量化。**
   `RangeOpCPU` 构造函数把 double 的 scale/offset 截成 float（`RangeOpCPU.cpp:72-75`），乘加也按 float32 进行（90-92 行）。域内往返不是恒等，而是带 ~1 ULP 级误差（Case E 实测最大 `1.79e-7`）。这是“数值可逆”与“变换可生成”之间差距的定量来源之一。

---

## 5. “变换可生成”与“数值可逆”必须区分

接入方常把两件事混为一谈，源码把它们分得很清楚：

| 概念 | 代码含义 | 是否可用于恢复高光 |
|---|---|---|
| **变换可生成（transform 可被构造/反向）** | `TRANSFORM_DIR_INVERSE` 总能通过 `getAsForward()` 交换边界生成一个合法的反向 Range（`RangeOpData.cpp:555-575`）；processor 永远建得出来，不报错 | 仅表示“有这条反向管线”，不表示信息还在 |
| **数值可逆（函数级可逆）** | 要求 `G(F(x)) = x` 对所有输入成立。只有 `RANGE_NO_CLAMP` 风格满足：`BuildRangeOp` 把它转成 MatrixOp（`RangeOp.cpp:276-280`、`RangeOpData.cpp:480-513`），纯仿射 `y=sx+o`，其反函数 `x=(y−o)/s` 对全部实数成立（float32 下仅舍入误差） | 是，但前提是正向**从未钳位** |

`RANGE_CLAMP`（默认值，`RangeTransform.h:70`）生成的 `F` 不是单射，数学上不存在反函数；OCIO 提供的“反向 Range”是**带新钳位的逆仿射**，在 `[c,d]` 内与真反函数重合，在区间外主动截断。`RangeTransformImpl::validate` 还要求 NO_CLAMP 必须双侧边界齐全（`RangeTransform.cpp:58-65`）——即想要数值可逆，就不能用缺失边界的单侧写法。

实测对照（Case C，NO_CLAMP 矩阵路径，增益 g=1.2）：`x=4.0` 正向得 2.6667、调色后 3.2、反向回到 4.8000（=1.2×4，仅 float32 误差），全程无截断；同样的输入在 CLAMP 路径（Case B）里 x=1.6 和 x=2.0 反向后都被钉在 1.5。

---

## 6. 为什么“正向 Range + 调色 + 反向 Range”看似抵消，却仍改变场景亮度

把链路写成 `H = G ∘ P ∘ F`，其中 `P` 是显示空间调色（以每通道增益 `g` 为例），`F=clamp(sx+o; c,d)`，`G=clamp((y−o)/s; a,b)`。

### 6.1 代数上“看似抵消”的部分

在未触及任何钳位的中间段（`a ≤ x ≤ b` 且调色后仍在 `[c,d]` 内），两个 clamp 都是恒等：

```
H(x) = (1/s)·(g·(s·x + o) − o)
     = g·x + o·(g − 1)/s
```

- 当 `o = 0`（边界含 0 的常见配置，如 `[0,1.5]→[0,1]`）：`H(x) = g·x`。**仿射项确实干净抵消，调色被等比搬回场景空间**——这就是“看起来抵消”的来源。
- 当 `o ≠ 0`：残留一项黑位偏移 `o(g−1)/s`，连仿射部分都不是恒等。

### 6.2 钳位项不参与抵消（场景亮度被改变的真正原因）

clamp 不是仿射，没有反函数，`G∘F ≠ identity`。分两类输入：

**(a) 原本就在域内的信号，被调色推出显示上限。**
Case B 实测（g=1.2）：

| 场景 x | F(x) | 调色后 | G 结果 | 相对原 x |
|---|---|---|---|---|
| 1.2 | 0.8000 | 0.9600 | 1.4400 | 正确放大 +20% |
| 1.4 | 0.9333 | 1.1200（>d=1） | **1.5000** | 期望 1.68，被反向钳位截掉 0.18 |
| 1.6 | 1.0（正向已钳位） | 1.2000 | **1.5000** | 反而比原值 −0.1 |
| 2.0 | 1.0 | 1.2000 | **1.5000** | −0.5，高光差异被抹平 |

即：正向钳位让 `x ≥ b` 的全部像素在显示空间共享同一个码值，调色对它们做的是**同一个数的相同修改**，反向再被压回 `b`——结果是整条高光滚降区（rolloff）以上的场景差异被压平成一个平台，场景亮度分布被不可逆地改变，与仿射是否抵消无关。

**(b) 单侧 Range（只钳高端，`minIn=NaN`）。**
`s=1,o=0` 且反向等于自身（第 3 节），Case D 实测：`x=1.5 → 1.1 → 1.1`。两次应用同一个 `min(1.1,·)`，幂等且无任何恢复能力。

### 6.3 处理器优化不会“救回”高光，但会改变落地形式

- `RangeOp::isInverse` 恒为 `false`（`RangeOp.cpp:91-98`），且优化器 `IsPairInverseEnabled` 对 Range 显式返回 `false`（`src/OpenColorIO/OpOptimizers.cpp:51-54`）：**正反对冲的两个 Range 永远不会被当作逆元对删除**，而是走 `OPTIMIZATION_COMP_RANGE` 的组合（`OpOptimizers.cpp:72`、`RangeOpData::compose`，`RangeOpData.cpp:352-431`）。
- `RangeOpData::isNoOp()` 恒为 `false`（264-268 行）：即使是恒等 Range（只钳 `[0,1]` 外的值）也保留；只有位于 op 链首/尾的恒等钳位才由 `RemoveLeadingClampIdentity` / `RemoveTrailingClampIdentity` 移除（`OpOptimizers.cpp:443-472`），链中间的钳位一律保留。
- Renderer 选择只影响性能分支，不改变数学：四种 Renderer 的钳位边界都是同一组 `minOut/maxOut`（`RangeOpCPU.cpp:74-75`）。
- `compose` 在两段 Range 区间不相交时会直接退化成**常量输出** Range（`RangeOpData.cpp:360-366, 396-402`；测试 `RangeOpData_tests.cpp:431-443` 锁定该行为），信息损失比单次钳位更彻底。
- 可分离前缀优化可能把 clamp 烘进 LUT1D 条目，源码自己注明这会带来插值差异（`OpOptimizers.cpp:536-540` 的 TODO）——钳位语义保留，但边界附近的插值数值与逐像素 Renderer 不完全相同。
- GPU 着色器（`RangeOpGPU.cpp`）逐字复刻同一组乘加与 min/max，CPU/GPU 结论一致。

---

## 7. 工程接入建议

1. **不要把“能创建 inverse Range”当作“能恢复高光”。** 可恢复区间严格等于正向域 `[minIn, maxIn]`；反向输出不可能越过该区间。需要超域高光（HDR headroom、逆向色调映射）时，必须在正向钳位**之前**旁路保留原始场景值，或使用独立的高光元数据/侧通道，Range 反变换本身无此能力。
2. **只需要位深/范围换算且要求往返无损时，用 `RANGE_NO_CLAMP`。** 它落地为 MatrixOp（`RangeOp.cpp:276-280`），全实数域数值可逆（float32 舍入除外），且校验强制双侧边界齐全。默认的 `RANGE_CLAMP` 一旦选了，信息损失即在第一个 op 发生。
3. **监看回写场景空间时，把回写值视为“被显示范围约束过的场景值”而非原值。** 对 `x ≥ b` 的像素，回写恒为 `b`；若调色增益 g>1，域内但靠近 `b` 的像素也会被反向钳位截断（6.2 表）。需要保留调色意图时，应在显示域保存调色结果，而不是用反向 Range 烘焙回场景域。
4. **单侧 Range（NaN 边界）的反向就是自身**，不要预期第二次应用能“解除”钳位；它是幂等的 `min/max`。
5. **依赖浮点一致性时按 float32 评估。** scale/offset 在 Renderer 构造时即截为 float（`RangeOpCPU.cpp:72-75`），域内往返误差量级 ~1e-7（Case E）；double 推导只用于建表与 cacheID。
6. **审查优化后的 processor 而非 transform 列表。** Range 逆元对不会被删除、恒等 Range 在链中间会保留、组合可能退化为常量 Range、separable-prefix 可能把钳位烘入 LUT——判断实际像素行为应以最终 opVec / shader 文本为准。

---

## 附：复算方法

```bash
python3 -I .range-analysis-scratch/verify.py
```

脚本以 float32 复刻 `fillScaleOffset` 的系数计算与四个 Renderer 的乘加/钳位顺序（含 NaN/Inf 处理），覆盖：域内往返误差扫描（Case E）、正向坍缩（Case F）、含调色增益的完整链路（Case B）、NO_CLAMP 矩阵对照（Case C）、单侧 Range 幂等性（Case D）。文中表格数值均为该脚本实际输出，并与 `tests/cpu/ops/range/RangeOpCPU_tests.cpp`、`RangeOpData_tests.cpp` 的既有测试用例相互印证（如 `inverse` 用例：`Range(0,1.5,0,1)` 反向与手工交换边界的正向结果逐值相同，`RangeOpCPU_tests.cpp:302-343`）。
