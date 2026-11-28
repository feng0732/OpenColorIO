# 参考空间桥接：视图变换与调色 Look 的衔接方式

本文分析 OpenColorIO（仓库 HEAD `22dd9c4`，版本 `2.7.0dev`）中
`DisplayViewTransform` 的 op 组装路径，回答三个问题：

1. 场景参考素材与显示参考素材进入同一显示视图时，**正向**从输入素材到显示值的可复算组合关系是什么；
2. **反向**链在什么条件下能恢复原场景含义；
3. 当配置里已有变换不足以支撑反向时，**责任在谁**。

文中所有结论都对应到具体源码位置；关键数值结论用仓库内已构建的
`build-fb2-baseline` 库实测复核（复现程序见第 9 节，已删除）。

---

## 1. 术语与记号

| 记号 | 含义 |
|---|---|
| `S` | `DisplayViewTransform` 的 `src` 色彩空间 |
| `D` | 该 display/view 解析出的 display color space |
| `V` | 该 view 的 `view_transform`（可能是 `ViewTransform` 或 `NamedTransform`） |
| `L = [l₁…lₙ]` | 该 view 的 `looks` 列表（`LookParseResult` 的某个 option 分支） |
| `Pᵢ` | 第 i 个 look 的 `process_space` |
| `ref(X)` | 色彩空间 X 的 `REFERENCE_SPACE_SCENE` / `REFERENCE_SPACE_DISPLAY` |
| `T_{X→ref}` | X 的 `to_reference` 正向，否则 `from_reference` 的反向（`ColorSpaceTransform.cpp:272`） |
| `T_{ref→X}` | X 的 `from_reference` 正向，否则 `to_reference` 的反向（`ColorSpaceTransform.cpp:310`） |
| `VT_f`, `VT_t` | `ViewTransform` 的 `from_reference` / `to_reference` |
| `B(a→b)` | 参考空间桥接：当 `a≠b` 时用**默认场景→显示视图变换**，否则恒等（`ColorSpaceTransform.cpp:348`） |
| `B_sd` | `config.getDefaultSceneToDisplayViewTransform()`（`Config.cpp:5168`） |

关于 `B` 的方向约定（`ColorSpaceTransform.cpp:348-390`）：

```
B(scene→display) = B_sd.from_reference 正向   ，若缺则 inverse(B_sd.to_reference)
B(display→scene) = B_sd.to_reference   正向   ，若缺则 inverse(B_sd.from_reference)
```

注意：**同一个桥接，两个方向分别使用两个不同的“已声明”变换**。这是后文责任边界的核心。

### 1.1 代码中的“方向”不是计算出来的逆

三处相邻的声明式配对都是同一套规则：**两个方向都存在时，各方向用各自的声明，互不校验是否为真正的互逆**。

| 对象 | 正向用 | 反向用 | 源码 |
|---|---|---|---|
| `ViewTransform` | `VT_f` 正向 | `VT_t` 正向（`VT_t` 缺失才用 `inverse(VT_f)`） | `DisplayViewTransform.cpp:196,234` |
| `Look` | `transform` 正向 | `inverse_transform` 正向（缺失才用 `inverse(transform)`） | `LookTransform.cpp:240-268` |
| `ColorSpace` | `to_reference` 正向 | `from_reference` 正向（缺失才取反向） | `ColorSpaceTransform.cpp:272-346` |
| `NamedTransform` | `transform` 正向 | `inverse_transform` 正向 | `NamedTransform.cpp:182-221` |

只有 OpData 层（矩阵、gamma、CDL、fixed-function 等）的逆是真正计算/映射出来的；
配置层的“逆”是**声明驱动**的。

---

## 2. 正向组合关系（可复算）

组装入口 `BuildDisplayOps`（`DisplayViewTransform.cpp:295`），分派在 `:458-497`
（正向）与 `:498-545`（反向）。名称解析发生在 `:356-441`：
`getDisplayViewTransformName` / `getResolvedDisplayViewColorSpaceName`。

### 2.1 分支 A：view 带 `view_transform`（或同名 `NamedTransform`）且无 look

```
F = T_{ref(D)→D}  ∘  (VT_f 正向，缺则 inverse(VT_t))  ∘  B(ref(S)→ref(V))  ∘  T_{S→ref(S)}
```

对应 `BuildSourceToDisplay`（`DisplayViewTransform.cpp:177-218`），四步依次是
`:188`（S→参考）、`:193`（桥接到 V 的参考类型）、`:196-207`（视图变换）、`:217`（参考→D）。

**关键点**：桥接发生在 `S` 的参考空间与 `V` 的参考空间之间，不是 `S` 与 `D` 之间。
所以“显示参考素材 + 场景参考视图变换”一定会插入一次
`B(display→scene)`，再应用 `VT_f`。若 `VT` 恰好就是默认场景→显示变换 `B_sd`，
则 `B(display→scene) = inverse(VT_f)`，两者在正向链里**自相抵消**：

> 实测（`src` 为显示参考、`view VT` 即默认 VT）：
> `0.1 → 0.15`，其中链为 `-0.2 → +0.2 → +0.05`，净效果只有 display CS 的 `+0.05`。
> 换一个 `default_view_transform` 后同样输入变成 `0.1 → 0.28`（链 `-0.07 → +0.2 → +0.05`）。

也就是说：**同一视图下，显示参考素材看到的“色调映射”取决于 `default_view_transform`
是否为该 view 自己用的那个变换**。接入方必须意识到这不是错误，而是桥接语义。

### 2.2 分支 B：view 只给 `colorspace`（无视图变换）

```
F = T_{ref(D)→D}  ∘  B(ref(S)→ref(D))  ∘  T_{S→ref(S)}
```

即 `BuildColorSpaceOps(currentCS, D)`（`DisplayViewTransform.cpp:494`）；
若 `S`、`D` 同参考类型则不插桥接。

### 2.3 分支 C：view 的 `view_transform` 实为 `NamedTransform`

```
F = T_{ref(D)→D}  ∘  NT 正向
```

（`BuildNamedTransformToDisplay`，`DisplayViewTransform.cpp:264-277`）。
**`NamedTransform` 没有参考空间类型，因此这条分支不做任何桥接**——
它是“已经含有正确域”的裸变换。反向为 `T_{D→ref(D)} ∘ inverse(NT)`
（`:279-293`）。实测往返为恒等（`0.1 → 0.18 → 0.1`）。

### 2.4 分支 D：view 的 `colorspace` 实为 `NamedTransform`

`F = T_{D→ref(D)} ∘ inverse(NT)`（`:471-478`），looks 在 NT 之前施加；
反向恰好相反（`:512-518`）。

### 2.5 带 Look 时的挂接位置

正向（`:461-469`）：**先施加 looks，再走 2.1~2.4**。

```
F = [2.1~2.4 的主体]  ∘  LookChain(S → … → Pₙ)
```

`LookChain` 由 `BuildLookOps(ops, currentCS, false, …)` 生成，逐 token 做
（`LookTransform.cpp:286-301`）：

```
currentCS := S
for token in looks:
    if currentCS ≠ Pᵢ :  BuildColorSpaceOps(currentCS → Pᵢ, dataBypass=true)   ← 内部自带桥接
    apply lᵢ 正向（用 transform，缺则 inverse(inverse_transform)）
    currentCS := Pᵢ
```

因此 **look 的 process space 一旦与素材不在同一参考空间，`BuildColorSpaceOps`
会在 look 前后各插入一次默认视图变换**（一次正向、一次反向）：

> 实测（场景参考素材、look 的 process space 为显示参考，默认 VT 的
> `from_reference=+0.2`、`to_reference=-0.2`）：
> 链为 `+0.2, -0.01, look(+0.1…), +0.01, -0.2, 视图 VT(+0.1), +0.05`，
> `0.1 → 0.35`；其中 `+0.2 / -0.2` 正是桥接与其反向，净值为零。

这就是“参考空间桥接衔接视图变换与调色 Look”的准确含义：
**桥接不仅出现在素材→视图变换之间，也出现在每个 look 的 process space 边界上**。

反向（`:498-543`）：

```
1) 先算出正向 looks 的最终 process space：vtSourceCS = LooksResultColorSpace(...)   (:508)
2) [2.1~2.4 的主体]⁻¹ ，作用域为 D → vtSourceCS
3) looks.reverse()                                                              (:538)
4) LookChain(vtSourceCS → … → S)                                                 (:539-542)
```

`vtSourceCS` 的计算方式是**真的把正向 look 链跑一遍**（`LookTransform.cpp:149-167`），
所以反向构建依赖正向 look 的资源（见 §5 的实测反例）。

`LookParseResult::reverse()`（`LookParse.cpp:103-115`）做两件事：反转 token 顺序、
翻转每个 token 的方向；注释明确“option 之间的优先级不反转”。

---

## 3. 反向链的精确形式

以分支 A + look 为例，记 `M = T_{ref(D)→D} ∘ VT_f ∘ B(ref(S)→ref(V))`：

```
F = M ∘ LookChain
I = LookChain⁻¹_decl ∘ M⁻¹_decl
M⁻¹_decl = T_{D→ref(D)} ∘ VT_t ∘ B(ref(V)→ref(S))          (DisplayViewTransform.cpp:222-262)
LookChain⁻¹_decl = 逐 token 反转顺序/方向，每个 look 用 inverse_transform（缺则 inverse(transform)）
```

符号层面（每个 op 都是可逆 op 时）`I∘F = Id`。测试
`tests/cpu/transforms/DisplayViewTransform_tests.cpp:1044 apply_fwd_inv` 正是这样断言的
（把正向与反向 `DisplayViewTransform` 放进 `GroupTransform`，要求优化后 `isNoOp()`）。

但**符号恒等**不等于**颜色可逆**，原因有三类，见下节。

---

## 4. 反向恢复“原场景含义”的条件

### 4.1 结构性条件（否则必然不还原）

1. **所有双声明配对必须真正互逆**：`VT_t = inverse(VT_f)`、`inverse_transform = inverse(transform)`、
   `from_reference = inverse(to_reference)`、桥接所用默认 VT 的两个方向亦然。
   OCIO 不做任何校验，也不合成中间逆。
   实测：`VT` 声明 `from=+0.2`、`to=+0.9`（配置合法、两个方向都能生成处理器），
   `0.1 → 1.15 → 1.2`，**不还原**。
2. **桥接与视图变换必须“同一对”**：若 `S`、`V` 参考类型不同，正向用 `B_sd.from_reference`，
   反向用 `B_sd.to_reference`。某些 view 用的 `VT` 不是 `B_sd` 时，正向是
   `VT_f ∘ B⁻¹`、反向是 `B ∘ VT_t`，这仍然可逆，但一旦 `B_sd` 两向不自洽就整体破功。
   实测：`look` 处于显示参考 process space、默认 VT `from=+0.2 / to=+0.9` 时
   `0.1 → 1.45 → 2.30`。
3. **两个方向必须选中同一个 look option 分支**。`looks: "+bad | +good"` 的正向按
   `ExceptionMissingFile` 回退挑到 `good`，反向**独立地**再挑一次，可能挑到 `bad`
   （`LookTransform.cpp:380-433`）。实测：正向 `0.1 → 0.45`（选 `good`），
   反向 `0.45 → -0.20`（选 `bad` 的 inverse）。
4. **`data_bypass` 设置一致**，且 `src`/`D` 的 data 属性一致。
   实测：`data_bypass=true` 时两方向都是 0 个 op（对称）；`false` 时两方向都按恒等处理。

### 4.2 数值性条件（结构对但会有误差）

5. **每个 op 在其关心域内单射且不截断**：
   - `Range` 的 clamp：反向会把域外值截断（实测 `-0.2 → 0.05 → 0.0`，域内 `0.1 → 0.15 → 0.1` 精确）；
   - 1D LUT 的非单调段会被 `initializeFromForward()` **压平**以求得唯一逆
     （`Lut1DOpData.cpp:967` “Flatten reversals”）：实测 `0.3 → 0.48 → 0.279`，**不还原**；
   - 奇异矩阵：配置合法、正向可建，反向在构建期抛
     `"Singular Matrix can't be inverted."`（`MatrixOpData.cpp:218`）；
   - 指数为 0：反向抛异常（`ExponentOp.cpp:329`）。
6. **求解方式一致**：LUT3D/LUT1D 的逆在 GPU 上只能是 FAST 近似
   （`Lut3DOp.cpp:202-219`、`Lut1DOp.cpp:156-171`，注释明确 “only fast inversion is supported
   on the GPU”）；CPU 默认优化级别也启用 `OPTIMIZATION_LUT_INV_FAST`（`OpOptimizers.cpp:390-397`）。
   实测（32³ LUT look、未声明 `inverse_transform`）：`0.1 → 0.294 → 0.1008`（默认优化）
   与 `0.1010`（`OPTIMIZATION_NONE`）。**可逆到 1e-3 量级，但不是位精确**。
7. **输入值位于各变换的共同单射域内**（HDR >1、负值、近黑都是常见破点）。

### 4.3 结论式表述

> 反向链能恢复原场景含义，当且仅当：
> **（a）每个被使用的“声明式配对”在其配置语义上是互逆的；**
> **（b）正反两次构建选中的 look option 分支相同；**
> **（c）在关心的取值域内各 op 无截断/无压缩、且逆的精度满足容差；**
> **（d）正反两侧使用相同的 `data_bypass`、优化标志与后端（CPU/GPU）。**
>
> 其中 (a)(b) 任一不满足时，**无论 OCIO 是否报错，颜色都不还原**。

---

## 5. 三个层次的结论必须分开

接入方常把下面三件事混为一谈，它们在本实现里是**三个独立、强度递增**的结论。

### L1 配置合法（`Config::validate()`，`Config.cpp:1493`）

只检查名字与结构：display/view/look/view_transform 是否存在；look 是否有
`process_space` 且该空间存在（`:2004-2053`）；带 `view_transform` 的 view 的
display color space 必须是显示参考（`:662-689`）；存在视图变换时其中至少一个是场景参考
（`:2056-2071`）；`default_view_transform` 必须指向一个存在的场景参考 VT（`:2079-2091`）；
文件路径只做字符串展开，**不检查文件是否真的存在**（`:2109-2190`）。

`validate()` **不检查**：任何互逆性、LUT 单调性、look 是否定义了 transform、
look option 是否会在两方向一致选中。实测：一个完全没有 `transform`/`inverse_transform`
的 look 是合法配置，正向静默变成 no-op（实测 op 数 3，look 不贡献任何 op）。

### L2 处理器可生成（`getProcessor` / `BuildDisplayOps`）

比 L1 强，但**仍然只对“请求的那个方向”成立**，并且可能在构建期抛异常：

- 缺失文件 → `ExceptionMissingFile`（look 回退机制依赖它，`LookTransform.cpp:415`）；
- 奇异矩阵反向 → 异常；
- 视图变换既无 `from_reference` 也无 `to_reference` → 异常（`DisplayViewTransform.cpp:208-213`）；
- 名称无法解析 → 异常（`DisplayViewTransform.cpp:305-306` 注释明确这是 `validate()` 的重复检查，
  因为“不保证调用过 validate”）。

实测：奇异矩阵 VT 的配置文件 `validate()` 通过、正向处理器建成、**反向处理器抛异常**；
`transform` 存在但 `inverse_transform` 指向缺失文件的 look，正向成功、反向抛异常。

### L3 颜色可逆（`I∘F ≈ Id` 于关心域）

最强，且**不能由 L1、L2 推导**。它要求 §4 的全部条件。实践判定方法：

```cpp
auto f  = config->getProcessor(dt, TRANSFORM_DIR_FORWARD);
auto i  = config->getProcessor(dt, TRANSFORM_DIR_INVERSE);
// 结构性检查
auto g = GroupTransform::Create();
g->appendTransform(dt);
auto dtInv = dt->createEditableCopy(); dtInv->setDirection(TRANSFORM_DIR_INVERSE);
g->appendTransform(dtInv);
OCIO_CHECK_ASSERT(config->getProcessor(g)
                    ->getOptimizedProcessor(BIT_DEPTH_F32, BIT_DEPTH_F32, OPTIMIZATION_DEFAULT)
                    ->isNoOp());                      // 与 tests/.../apply_fwd_inv 同法
// 数值检查：对代表性像素（0、近黑、1、HDR>1、负值）跑 f 再跑 i
```

注意：`isNoOp()` 用的是**同一个配置对象**的两次构建，因此它不会发现
“look option 在两方向被独立选中”这类差异（因为 GroupTransform 里是同一个 `dt` 的正反两份，
各自独立构建）——所以数值探针检查不可省略。

---

## 6. 责任边界：配置里已有变换不足时归谁

按“谁有能力修复、谁应承担后果”划分：

| 失效模式 | 归属 | 依据 |
|---|---|---|
| 名称/引用错误、look 缺 `process_space` | 配置作者 | `Config.cpp:2004-2053` 会报 |
| `validate()` 通过但文件不存在 | 配置作者 + 部署方 | 校验只做字符串展开（`Config.cpp:2109`） |
| `from_reference` 与 `to_reference` 不互逆 | **配置作者** | OCIO 只按声明各取所用，绝不校验、绝不合成（`ColorSpaceTransform.cpp:272-346`, `DisplayViewTransform.cpp:196/234`） |
| `inverse_transform` 不是 `transform` 的逆 | **配置作者** | 同上（`LookTransform.cpp:240-268`） |
| look 需要“真逆”但只给了正向（如 3D LUT） | 配置作者 | 文档明确要求提供 `inverse_transform`（`docs/guides/authoring/looks.rst:82-90`） |
| LUT 非单调 / 有截断位深 | 配置作者（LUT 供应方） | 反向被压平（`Lut1DOpData.cpp:967`）；文档未承诺精确逆 |
| 桥接用哪个 VT | **OCIO 实现 + 配置作者共同** | OCIO 决定用 `default_view_transform`（`Config.cpp:5168`）；作者决定它是什么、以及两个方向是否自洽 |
| look option 回退分支不一致 | **OCIO 实现**（当前语义缺陷） | 两方向独立执行回退（`LookTransform.cpp:380-433`），无一致性保证 |
| 反向在构建期报错（奇异矩阵等） | OCIO 正确行为 | 无法构造逆时抛异常，而不是静默给出错误颜色 |
| “处理器能建”被误当作“颜色可逆” | **接入方** | 这是 L2 与 L3 的混淆，见 §5 |
| GPU 与 CPU 结果不一致（FAST 逆） | 接入方（需固定后端） | `Lut3DOp.cpp:207`, `Lut1DOp.cpp:161` |
| data 空间被当作颜色处理 | 配置作者 + 接入方 | `data_bypass` 默认 true 且两方向对称；置 false 视为普通空间 |

**归纳**：OCIO 的责任边界是
（i）正确解析名称与 display/view 别名；
（ii）在正确的挂接点插入参考空间桥接；
（iii）**忠实执行使用方声明的方向**；
（iv）在确实无法构造逆时抛异常。
OCIO **不负责**保证互逆、不负责修复非单调 LUT、不负责让两方向的 look 回退选择一致。
因此“配置里已有变换不足”时，默认归配置作者；唯一的例外是 look option 回退的不对称，
那是实现侧应当补齐的一致性（至少应提供让接入方检测到的手段）。

---

## 7. 实测汇总（可复算）

配置基线（除特别说明外）：`scene_linear = lin`（场景参考）；view =
`view_transform: scene_vt, display_colorspace: dispCS`；`scene_vt.from_scene_reference = +0.2/+0.2/+0.4`；
`dispCS.from_display_reference = +0.05`。输入取 `(x, x, x)`，只列 R 通道。

| # | 场景 | 正向 | 反向回代 | 结论 |
|---|---|---|---|---|
| 1 | 基线：`lin` 源 + `lin` process space look `+0.1/+0.2/+0.3` | `0.0 → 0.35` | `0.0`（误差 ~1e-7） | 可逆 |
| 2 | `S=lin`，无 look | `0.1 → 0.35` | `0.1` | 可逆 |
| 3 | `S=dpyin`（显示参考），view VT 即默认 VT | `0.1 → 0.15` | `0.1` | 可逆；VT 被桥接抵消 |
| 4 | 同 3，但 `default_view_transform=other_vt` | `0.1 → 0.28` | `0.1` | 可逆；颜色含义随默认 VT 变 |
| 5 | `VT from=+0.2, to=+0.9` | `0.1 → 1.15` | `1.20` | **不还原** |
| 6 | look `transform=+0.1`，`inverse_transform=-0.7` | `0.1 → 0.45` | `0.60` | **不还原** |
| 7 | 默认 VT 桥接两向不自洽（look 在显示参考 PS） | `0.1 → 1.45` | `2.30` | **不还原** |
| 8 | `looks: "+bad \| +good"`，bad 缺正向文件 | `0.1 → 0.45`（选 good） | `-0.20`（选 bad⁻¹） | **不还原** |
| 9 | 1D LUT look 非单调 | `0.3 → 0.48` | `0.279` | **不还原** |
| 10 | 32³ LUT3D look，无 `inverse_transform` | `0.1 → 0.294` | `0.1008`（默认优化）/`0.1010`（NONE） | 近似可逆 |
| 11 | 视图变换为奇异矩阵 | 正向可建 | 构建期异常 | 不可逆（显式报错） |
| 12 | 视图变换为 `Range` 截断 | `-0.2 → 0.05` | `0.0` | 域外不可逆；域内精确 |
| 13 | `src` 为 data 空间，`data_bypass=true` | 0 op | 0 op | 对称旁路 |
| 14 | `view_transform` 为 `NamedTransform` | `0.1 → 0.18` | `0.1` | 可逆（无桥接） |

表 5/6/7 的共同点：**配置全部 `validate()` 通过、两个方向的处理器都能建成**，
只是颜色不还原——这正是 §5 中 L2 与 L3 必须分开的理由。

---

## 8. 给接入方的接受依据（建议落到实处）

接入方接受“同一视图的正向显示与反向预览具有一致色彩含义”时，至少应固定以下证据链：

1. **L1**：`config->validate()` 通过，且记录使用的 `ocio_profile_version`、
   `default_view_transform` 与 view 的 `looks` 字符串（这三者决定桥接与调色挂接点）。
2. **L2**：对**两个方向**分别 `getProcessor(dt, dir)`，确认均不抛异常；
   记录 `createGroupTransform()` 的完整 op 列表（这是“可复算”的直接证据）。
3. **L3-结构**：正向 + 反向拼成 `GroupTransform`，在 `OPTIMIZATION_DEFAULT` 下断言 `isNoOp()`。
4. **L3-数值**：对代表性像素集（0、1e-4、0.18、1.0、HDR 4.0、负值）跑正反两遍，
   误差门限建议按 LUT 分辨率分档（含 LUT 逆时 1e-3，纯矩阵/曲线时 1e-5）。
5. **一致性审计**：逐项核对双声明配对互逆（`from/to`、`transform/inverse_transform`）、
   `default_view_transform` 的两向自洽、look option 在两方向选中的分支相同
   （可通过比较两侧 `GroupTransform` 中的 op 序列来发现不对称）。
6. **后端固定**：若同时使用 CPU 与 GPU，明确 GPU 逆一律走 FAST 近似，
   两端结果不作为同一精度承诺。
7. **适用范围声明**：把监看结果的正确性声明限定为“经上述 1–6 验证的
   （配置版本、default_view_transform、view、looks 字符串、优化标志、后端）”这一具体组合，
   而不是笼统地宣称“配置合法即可逆”。

---

## 9. 复现方式

上述数值均由 `build-fb2-baseline`（`libOpenColorIO.so.2.7.0`）链接的临时 C++ 程序产生：
构造 `Config::CreateFromFile` → `validate()` → `DisplayViewTransform` →
`getProcessor(..., dir)` → `getDefaultCPUProcessor()->applyRGBA()` → 比对。
临时程序位于工作区 `.scratch-verify/`，未纳入版本控制，分析完成后已删除；
仓库源码本身未做任何修改。

---

## 10. 主要源码索引

| 主题 | 位置 |
|---|---|
| 正向组装（含桥接） | `src/OpenColorIO/transforms/DisplayViewTransform.cpp:177-218` |
| 反向组装（含桥接） | `src/OpenColorIO/transforms/DisplayViewTransform.cpp:222-262` |
| NamedTransform 分支（无桥接） | `src/OpenColorIO/transforms/DisplayViewTransform.cpp:264-293` |
| 方向分派、look 挂接、`LooksResultColorSpace` | `src/OpenColorIO/transforms/DisplayViewTransform.cpp:295-547` |
| 参考空间桥接实现 | `src/OpenColorIO/transforms/ColorSpaceTransform.cpp:348-390` |
| 色彩空间参考转换 | `src/OpenColorIO/transforms/ColorSpaceTransform.cpp:272-346` |
| look 逐 token 执行 / process space 转换 / option 回退 | `src/OpenColorIO/transforms/LookTransform.cpp:200-303, 363-435` |
| 正向 look 结果空间 | `src/OpenColorIO/transforms/LookTransform.cpp:149-167` |
| look 顺序与方向反转 | `src/OpenColorIO/LookParse.cpp:103-115` |
| 默认场景→显示 VT 的选择 | `src/OpenColorIO/Config.cpp:5168-5193` |
| 配置校验（look / VT / 视图） | `src/OpenColorIO/Config.cpp:1493, 2004-2091, 662-689` |
| NamedTransform 方向取舍 | `src/OpenColorIO/NamedTransform.cpp:182-221` |
| LUT 逆的优化替换（FAST 近似） | `src/OpenColorIO/OpOptimizers.cpp:390-...` |
| GPU 逆仅支持 FAST | `src/OpenColorIO/ops/lut3d/Lut3DOp.cpp:202-219`、`ops/lut1d/Lut1DOp.cpp:156-171` |
| 1D LUT 非单调被压平 | `src/OpenColorIO/ops/lut1d/Lut1DOpData.cpp:921-1060`（`:967`） |
| 奇异矩阵反向抛异常 | `src/OpenColorIO/ops/matrix/MatrixOpData.cpp:218, 259` |
| 零指数反向抛异常 | `src/OpenColorIO/ops/exponent/ExponentOp.cpp:329` |
| 正反拼合为 no-op 的既有测试 | `tests/cpu/transforms/DisplayViewTransform_tests.cpp:1044` |
