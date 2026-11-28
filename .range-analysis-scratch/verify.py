# Recomputation of OCIO Range op math (float32 path), based on:
#   RangeOpData::fillScaleOffset / getAsForward
#   RangeOpCPU.cpp renderers (RangeScaleMinMax / RangeMinMax / RangeMin / RangeMax)
import struct, math

def f32(x):
    return struct.unpack('f', struct.pack('f', x))[0]

NAN = float('nan'); INF = float('inf')

def scale_offset(a, b, c, d):
    # fillScaleOffset: both bounds set
    s = (d - c) / (b - a)
    o = c - s * a
    return s, o

def clamp(x, lo, hi):
    # MathUtils.h Clamp: min(max(lo, a), hi); NaN -> lo
    return min(max(lo, x), hi)

def range_fwd(x, a, b, c, d):
    # RangeScaleMinMaxRenderer, float32 constants and float32 mul/add
    s, o = scale_offset(a, b, c, d)
    s32, o32 = f32(s), f32(o)
    t = f32(f32(f32(x) * s32) + o32)
    return clamp(t, f32(c), f32(d))

def range_inv(y, a, b, c, d):
    # getAsForward swaps (a,b)<->(c,d), then same renderer
    return range_fwd(y, c, d, a, b)

print("=== Case A: scene [0,1.5] -> display [0,1], s = 2/3 ===")
a,b,c,d = 0.0, 1.5, 0.0, 1.0
s,o = scale_offset(a,b,c,d)
print("double s =", s, " float32 s =", f32(s))
for x in [0.0, 0.1, 1.0, 1.2, 1.4999999, 1.5, 2.0, 4.0, INF, NAN]:
    y = range_fwd(x, a,b,c,d)
    xr = range_inv(y, a,b,c,d)
    print(f"x={x!r:>10} -> fwd y={y!r:>10} -> inv x'={xr!r:>10}")

print()
print("=== Case B: fwd Range, grading gain g=1.2 (float32), inv Range ===")
g = f32(1.2)
for x in [0.5, 1.0, 1.2, 1.4, 1.6, 2.0]:
    y = range_fwd(x, a,b,c,d)
    y2 = f32(y * g)                       # grading in display space
    xr = range_inv(y2, a,b,c,d)
    print(f"x={x:5} -> display {y:.7f} -> graded {y2:.7f} -> back to scene {xr:.7f}  delta={xr-x:+.7f}")

print()
print("=== Case C: same chain but RANGE_NO_CLAMP (pure affine matrix) ===")
def affine(x, s, o):
    return f32(f32(f32(x)*f32(s)) + f32(o))
s_f, o_f = f32(s), f32(o)
s_i, o_i = f32(1.0/s), f32(-(1.0/s)*0.0)  # inverse affine of (s, o=0)
for x in [0.5, 1.0, 1.4, 2.0, 4.0]:
    y = affine(x, s_f, o_f)
    y2 = f32(y * g)
    xr = affine(y2, s_i, o_i)
    print(f"x={x:5} -> {y:.7f} -> graded {y2:.7f} -> inv {xr:.7f}  (g*x = {f32(g*x):.7f})")

print()
print("=== Case D: one-sided max-only Range (NaN,1.1); inverse == itself ===")
def max_renderer(x, hi):
    return min(f32(hi), f32(x))
for x in [0.5, 1.05, 1.1, 1.5, 3.0]:
    once = max_renderer(x, 1.1)
    twice = max_renderer(once, 1.1)
    print(f"x={x:5} -> R(x)={once:.4f} -> R(R(x))={twice:.4f}")

print()
print("=== Case E: float32 roundtrip error inside the reversible interval ===")
worst = 0.0; worstx = None
for k in range(0, 1500001):
    x = k / 1000000.0  # scan [0, 1.5]
    y = range_fwd(x, a,b,c,d)
    xr = range_inv(y, a,b,c,d)
    e = abs(xr - x)
    if e > worst: worst, worstx = e, x
print(f"max |x'-x| over [0,1.5] = {worst:.3e} at x={worstx}")

print()
print("=== Case F: collapse width — every x >= b maps to same display value ===")
ys = {range_fwd(x, a,b,c,d) for x in [1.5, 1.6, 2.0, 10.0, INF]}
print("forward outputs for x in {1.5,1.6,2,10,inf}:", ys)
print("inverse of display 1.0 =", range_inv(1.0, a,b,c,d))
