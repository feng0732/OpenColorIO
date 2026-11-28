// SPDX-License-Identifier: BSD-3-Clause
// Copyright Contributors to the OpenColorIO Project.


#include <algorithm>
#include <cmath>
#include <initializer_list>
#include <limits>

#include "DynamicProperty.h"
#include "ops/gradinghuecurve/GradingHueCurve.cpp"

#include "testutils/UnitTest.h"

namespace OCIO = OCIO_NAMESPACE;

OCIO_ADD_TEST(GradingHueCurve, basic)
{
    auto curve = OCIO::GradingBSplineCurve::Create({ { 0.f,0.f },{ 0.2f,0.2f },
                                                    { 0.5f,0.7f },{ 1.f,1.f } }, OCIO::HUE_HUE);
    OCIO::ConstGradingBSplineCurveRcPtr curveHH = curve;
    OCIO_CHECK_EQUAL(0.2f, curveHH->getControlPoint(1).m_y);
    curve->getControlPoint(1).m_y = 0.3f;
    OCIO_CHECK_EQUAL(0.3f, curveHH->getControlPoint(1).m_y);
    OCIO::ConstGradingBSplineCurveRcPtr curveHS = OCIO::GradingBSplineCurve::Create(4, OCIO::HUE_SAT);
    OCIO::ConstGradingBSplineCurveRcPtr curveHL = OCIO::GradingBSplineCurve::Create(3, OCIO::HUE_LUM);
    OCIO::ConstGradingBSplineCurveRcPtr curveLS = OCIO::GradingBSplineCurve::Create(2, OCIO::LUM_SAT);
    OCIO::ConstGradingBSplineCurveRcPtr curveSS = OCIO::GradingBSplineCurve::Create(2, OCIO::SAT_SAT);
    OCIO::ConstGradingBSplineCurveRcPtr curveLL = OCIO::GradingBSplineCurve::Create(2, OCIO::LUM_LUM);
    OCIO::ConstGradingBSplineCurveRcPtr curveSL = OCIO::GradingBSplineCurve::Create(2, OCIO::SAT_LUM);
    OCIO::ConstGradingBSplineCurveRcPtr curveHFX = OCIO::GradingBSplineCurve::Create(2, OCIO::HUE_FX);

    // The Create function takes 8 pointers to curves and creates new curves that are copies of
    // the 8 parameters.  First try to create one using curveHH instead of curveSS.
    OCIO_CHECK_THROW_WHAT(auto badHueCurve = OCIO::GradingHueCurve::Create(curveHH, curveHS, curveHL, curveLS,
                                                                           curveHH, curveLL, curveSL, curveHFX),
                          OCIO::Exception,
                          "GradingHueCurve validation failed: 'sat_sat' curve is of the wrong BSplineType.");

    // Now create a valid one.
    auto hueCurve = OCIO::GradingHueCurve::Create(curveHH, curveHS, curveHL, curveLS,
                                                  curveSS, curveLL, curveSL, curveHFX);
    OCIO_REQUIRE_ASSERT(hueCurve);
    OCIO_CHECK_NO_THROW(hueCurve->validate());

    OCIO_REQUIRE_ASSERT(hueCurve->getCurve(OCIO::HUE_HUE));
    OCIO_REQUIRE_ASSERT(hueCurve->getCurve(OCIO::HUE_SAT));
    OCIO_REQUIRE_ASSERT(hueCurve->getCurve(OCIO::HUE_LUM));
    OCIO_REQUIRE_ASSERT(hueCurve->getCurve(OCIO::LUM_SAT));
    OCIO_REQUIRE_ASSERT(hueCurve->getCurve(OCIO::SAT_SAT));
    OCIO_REQUIRE_ASSERT(hueCurve->getCurve(OCIO::LUM_LUM));
    OCIO_REQUIRE_ASSERT(hueCurve->getCurve(OCIO::SAT_LUM));
    OCIO_REQUIRE_ASSERT(hueCurve->getCurve(OCIO::HUE_FX));
    OCIO_CHECK_THROW_WHAT(hueCurve->getCurve(OCIO::HUE_NUM_CURVES), OCIO::Exception,
                         "The HueCurveType provided is illegal");

    // Validate that the Create function made copies of its curve arguments.
    OCIO::GradingBSplineCurveRcPtr copiedCurve = hueCurve->getCurve(OCIO::HUE_HUE);
    OCIO_CHECK_EQUAL(0.3f, copiedCurve->getControlPoint(1).m_y);
    curve->getControlPoint(1).m_y = 0.4f;
    OCIO_CHECK_EQUAL(0.4f, curve->getControlPoint(1).m_y);
    OCIO_CHECK_EQUAL(0.3f, copiedCurve->getControlPoint(1).m_y);

    // Set the type to the wrong BSpline type and re-validate.
    copiedCurve->setSplineType(OCIO::DIAGONAL_B_SPLINE);
    OCIO_CHECK_THROW_WHAT(hueCurve->validate(), OCIO::Exception,
                         "GradingHueCurve validation failed: 'hue_hue' curve is of the wrong BSplineType.");
    // Turn on drawCurveOnly mode and verify that any spline type is now allowed.
    hueCurve->setDrawCurveOnly(true);
    OCIO_CHECK_NO_THROW(hueCurve->validate());

    // Test default curves.
    auto hueCurveLin = OCIO::GradingHueCurve::Create(OCIO::GRADING_LIN);
    auto hueCurveLog = OCIO::GradingHueCurve::Create(OCIO::GRADING_LOG);
    auto hueCurveVideo = OCIO::GradingHueCurve::Create(OCIO::GRADING_VIDEO);
    OCIO_REQUIRE_ASSERT(hueCurveLin && hueCurveLog && hueCurveVideo);
    OCIO_CHECK_ASSERT(*hueCurveLog == *hueCurveVideo);
    OCIO_CHECK_ASSERT(*hueCurveLog != *hueCurveLin);

    OCIO_CHECK_ASSERT(*hueCurveLog->getCurve(OCIO::HUE_LUM) ==
                      *hueCurveLog->getCurve(OCIO::HUE_SAT));
    OCIO_CHECK_ASSERT(*hueCurveLog->getCurve(OCIO::SAT_SAT) ==
                      *hueCurveLog->getCurve(OCIO::LUM_LUM));
    OCIO_CHECK_ASSERT(*hueCurveLog->getCurve(OCIO::LUM_SAT) ==
                      *hueCurveLog->getCurve(OCIO::SAT_LUM));
    OCIO_CHECK_ASSERT(*hueCurveLog->getCurve(OCIO::HUE_HUE) !=
                      *hueCurveLog->getCurve(OCIO::HUE_SAT));
    OCIO_CHECK_EQUAL(3,    hueCurveLog->getCurve(OCIO::LUM_LUM)->getNumControlPoints());
    OCIO_CHECK_EQUAL(0.f,  hueCurveLog->getCurve(OCIO::LUM_LUM)->getControlPoint(0).m_x);
    OCIO_CHECK_EQUAL(0.f,  hueCurveLog->getCurve(OCIO::LUM_LUM)->getControlPoint(0).m_y);
    OCIO_CHECK_EQUAL(0.5f, hueCurveLog->getCurve(OCIO::LUM_LUM)->getControlPoint(1).m_x);
    OCIO_CHECK_EQUAL(0.5f, hueCurveLog->getCurve(OCIO::LUM_LUM)->getControlPoint(1).m_y);
    OCIO_CHECK_EQUAL(1.f,  hueCurveLog->getCurve(OCIO::LUM_LUM)->getControlPoint(2).m_x);
    OCIO_CHECK_EQUAL(1.f,  hueCurveLog->getCurve(OCIO::LUM_LUM)->getControlPoint(2).m_y);

    OCIO_CHECK_ASSERT(*hueCurveLin->getCurve(OCIO::HUE_LUM) ==
                      *hueCurveLin->getCurve(OCIO::HUE_SAT));
    OCIO_CHECK_ASSERT(*hueCurveLin->getCurve(OCIO::SAT_SAT) !=
                      *hueCurveLin->getCurve(OCIO::LUM_LUM));
    OCIO_CHECK_ASSERT(*hueCurveLin->getCurve(OCIO::LUM_SAT) !=
                      *hueCurveLin->getCurve(OCIO::SAT_LUM));
    OCIO_CHECK_ASSERT(*hueCurveLin->getCurve(OCIO::HUE_HUE) !=
                      *hueCurveLin->getCurve(OCIO::HUE_SAT));
    OCIO_CHECK_EQUAL(3,    hueCurveLin->getCurve(OCIO::LUM_LUM)->getNumControlPoints());
    OCIO_CHECK_EQUAL(-7.f, hueCurveLin->getCurve(OCIO::LUM_LUM)->getControlPoint(0).m_x);
    OCIO_CHECK_EQUAL(-7.f, hueCurveLin->getCurve(OCIO::LUM_LUM)->getControlPoint(0).m_y);
    OCIO_CHECK_EQUAL(0.f,  hueCurveLin->getCurve(OCIO::LUM_LUM)->getControlPoint(1).m_x);
    OCIO_CHECK_EQUAL(0.f,  hueCurveLin->getCurve(OCIO::LUM_LUM)->getControlPoint(1).m_y);
    OCIO_CHECK_EQUAL(7.f,  hueCurveLin->getCurve(OCIO::LUM_LUM)->getControlPoint(2).m_x);
    OCIO_CHECK_EQUAL(7.f,  hueCurveLin->getCurve(OCIO::LUM_LUM)->getControlPoint(2).m_y);

    OCIO_CHECK_ASSERT(!hueCurveLin->getDrawCurveOnly());
    hueCurveLin->setDrawCurveOnly(true);
    OCIO_CHECK_ASSERT(hueCurveLin->getDrawCurveOnly());

    // Validate that the other Create function made copies of its arguments.
    auto hueCurveLinCopy = OCIO::GradingHueCurve::Create(hueCurveLin);
    OCIO_REQUIRE_ASSERT(hueCurveLinCopy);
    OCIO_CHECK_ASSERT(hueCurveLin != hueCurveLinCopy);
    // Use overloaded op== to compare the contents of the curves.
    OCIO_CHECK_ASSERT(*hueCurveLin == *hueCurveLinCopy);

    OCIO_CHECK_ASSERT(hueCurveLinCopy->getDrawCurveOnly());

    // Test createEditableCopy.
    hueCurveLinCopy = hueCurveLin->createEditableCopy();
    OCIO_REQUIRE_ASSERT(hueCurveLinCopy);
    OCIO_CHECK_ASSERT(hueCurveLin != hueCurveLinCopy);
    OCIO_CHECK_ASSERT(*hueCurveLin == *hueCurveLinCopy);

    // Test op<<.
    std::ostringstream oss;
    oss << *hueCurveLin;
    OCIO_CHECK_EQUAL(std::string(
        "<hue_hue=<control_points=[<x=0, y=0><x=0.166667, y=0.166667>"
            "<x=0.333333, y=0.333333><x=0.5, y=0.5><x=0.666667, y=0.666667><x=0.833333, y=0.833333>]>, "
        "hue_sat=<control_points=[<x=0, y=1><x=0.166667, y=1><x=0.333333, y=1><x=0.5, y=1>"
            "<x=0.666667, y=1><x=0.833333, y=1>]>, "
        "hue_lum=<control_points=[<x=0, y=1><x=0.166667, y=1><x=0.333333, y=1><x=0.5, y=1>"
            "<x=0.666667, y=1><x=0.833333, y=1>]>, "
        "lum_sat=<control_points=[<x=-7, y=1><x=0, y=1><x=7, y=1>]>, "
        "sat_sat=<control_points=[<x=0, y=0><x=0.5, y=0.5><x=1, y=1>]>, "
        "lum_lum=<control_points=[<x=-7, y=-7><x=0, y=0><x=7, y=7>]>, "
        "sat_lum=<control_points=[<x=0, y=1><x=0.5, y=1><x=1, y=1>]>, "
        "hue_fx=<control_points=[<x=0, y=0><x=0.166667, y=0><x=0.333333, y=0><x=0.5, y=0>"
            "<x=0.666667, y=0><x=0.833333, y=0>]>>"),
        oss.str());
}

OCIO_ADD_TEST(GradingHueCurve, curves)
{
    auto curves = OCIO::GradingHueCurve::Create(OCIO::GRADING_VIDEO);
    OCIO_CHECK_ASSERT(curves->isIdentity());
    // Use non const curve accessor to modify one of the spline curves.
    OCIO::GradingBSplineCurveRcPtr spline = curves->getCurve(OCIO::HUE_SAT);
    OCIO_CHECK_EQUAL(curves->getCurve(OCIO::HUE_SAT)->getNumControlPoints(), 6);
    // For this spline type, all y values must be 1. to be an identity.
    OCIO_CHECK_ASSERT(curves->isIdentity());
    spline->getControlPoint(3).m_x = 0.9f;
    spline->getControlPoint(3).m_y = 1.1f;
    OCIO_CHECK_ASSERT(!curves->isIdentity());
    spline->getControlPoint(3).m_y = 1.f;
    OCIO_CHECK_ASSERT(curves->isIdentity());
    spline->setNumControlPoints(4);
    OCIO_CHECK_EQUAL(4, spline->getNumControlPoints());

    // Changing the pointer does not change the curves.
    auto newSpline = OCIO::GradingBSplineCurve::Create({ { 0.f,0.f },{ 1.f,2.f } });
    spline = newSpline;
    OCIO_CHECK_EQUAL(curves->getCurve(OCIO::HUE_SAT)->getNumControlPoints(), 4);
}

OCIO_ADD_TEST(GradingHueCurve, max_ctrl_pnts)
{
    auto hueCurve = OCIO::GradingHueCurve::Create(OCIO::GRADING_VIDEO);
    for (int c = 0; c < OCIO::HUE_NUM_CURVES; ++c)
    {
        // Use non const curve accessor to modify the curves.
        OCIO::GradingBSplineCurveRcPtr spline = hueCurve->getCurve(static_cast<OCIO::HueCurveType>(c));
        spline->setNumControlPoints(28);
    }

    OCIO::DynamicPropertyGradingHueCurveImplRcPtr res;
    OCIO_CHECK_THROW_WHAT(res = std::make_shared<OCIO::DynamicPropertyGradingHueCurveImpl>(hueCurve, false),
                         OCIO::Exception, "Hue curve: maximum number of control points reached");
}

namespace
{

// Periodic grading contract helpers.  A colorist edits the hue curves on a circular
// hue wheel where hues 0 and 1 are the same physical color (the "seam").  The
// expectations below are derived from the curve constraints (periodicity, the
// identity convention of each curve type, monotonicity and the control points), not
// from golden pixel values, so that a result which is numerically smooth across the
// seam but maps to the wrong hue is still rejected.

constexpr float kSeamEps   = 1e-4f;  // Distance from the seam on either side.
constexpr float kRateDelta = 1e-3f;  // Step used for the finite-difference rate.
constexpr float kSeamTol   = 2e-3f;  // Fitted splines only approximate the data.
constexpr float kInterpTol = 5e-3f;  // Control-point interpolation tolerance.
constexpr float kRateTol   = 6e-2f;  // One-sided local-rate agreement tolerance.

// Wrap a periodic (hue) value into [0, 1).
float WrapHue(float h)
{
    return h - std::floor(h);
}

// Shortest distance between two hues on the hue wheel.  Two hues that differ by a
// whole number of turns denote the identical color.
float HueCircularDistance(float a, float b)
{
    const float d = std::fabs(WrapHue(a) - WrapHue(b));
    return std::min(d, 1.f - d);
}

// Finite-difference local rate (derivative) of a curve evaluated through the fitted
// knots/coefficients, i.e. the same representation the CPU renderer consumes.
float LocalRate(const OCIO::GradingBSplineCurveImpl::KnotsCoefs & kc,
                int curveIdx, float x, float identityX, float delta)
{
    const float y0 = kc.evalCurve(curveIdx, x, identityX);
    const float y1 = kc.evalCurve(curveIdx, x + delta, identityX);
    return (y1 - y0) / delta;
}

// Build identity curves for every slot except the ones being tested, so that the
// dynamic property only holds knots/coefficients for the curves under examination.
OCIO::GradingHueCurveRcPtr MakeHueCurveWith(OCIO::ConstGradingBSplineCurveRcPtr hh,
                                            OCIO::ConstGradingBSplineCurveRcPtr hs,
                                            OCIO::ConstGradingBSplineCurveRcPtr hl,
                                            OCIO::ConstGradingBSplineCurveRcPtr hfx)
{
    auto lumSat = OCIO::GradingBSplineCurve::Create({ {0.f, 1.f}, {1.f, 1.f} },
                                                     OCIO::LUM_SAT);
    auto satSat = OCIO::GradingBSplineCurve::Create({ {0.f, 0.f}, {1.f, 1.f} },
                                                     OCIO::SAT_SAT);
    auto lumLum = OCIO::GradingBSplineCurve::Create({ {0.f, 0.f}, {1.f, 1.f} },
                                                     OCIO::LUM_LUM);
    auto satLum = OCIO::GradingBSplineCurve::Create({ {0.f, 1.f}, {1.f, 1.f} },
                                                     OCIO::SAT_LUM);
    return OCIO::GradingHueCurve::Create(hh, hs, hl, lumSat, satSat, lumLum, satLum, hfx);
}

}  // anon

OCIO_ADD_TEST(GradingHueCurve, periodic_seam_hue_hue_contract)
{
    // The HUE_HUE curve remaps hues: the diagonal is the identity and the curve is
    // monotonic and periodic.  Edit it into a constant +0.1 hue rotation:
    //     f(0) = 0.1, f(0.45) = 0.55, f(0.9) = 1.0 (which wraps back to hue 0).
    auto hh = OCIO::GradingBSplineCurve::Create(
        { {0.00f, 0.10f}, {0.45f, 0.55f}, {0.90f, 1.00f} }, OCIO::HUE_HUE);

    // Every other curve stays at its identity.
    auto hs  = OCIO::GradingBSplineCurve::Create({ {0.f, 1.f}, {0.9f, 1.f} }, OCIO::HUE_SAT);
    auto hl  = OCIO::GradingBSplineCurve::Create({ {0.f, 1.f}, {0.9f, 1.f} }, OCIO::HUE_LUM);
    auto hfx = OCIO::GradingBSplineCurve::Create({ {0.f, 0.f}, {0.9f, 0.f} }, OCIO::HUE_FX);

    auto curves = MakeHueCurveWith(hh, hs, hl, hfx);
    OCIO::DynamicPropertyGradingHueCurveImpl dp(curves, false);
    const auto & kc = dp.getKnotsCoefs();

    const int idx = static_cast<int>(OCIO::HUE_HUE);

    // 1. Periodic seam contract: hues evaluated just below 1 and just above 0 must
    //    denote the same color.  Comparing the raw float values alone would be wrong
    //    (they legitimately differ by ~1); compare on the hue wheel instead.
    const float hueRight = kc.evalCurve(idx, kSeamEps, kSeamEps);
    const float hueLeft  = kc.evalCurve(idx, 1.f - kSeamEps, 1.f - kSeamEps);
    OCIO_CHECK_CLOSE(HueCircularDistance(hueRight, hueLeft), 0.f, kSeamTol);

    // 2. The edited mapping must agree with the curve parameters: a +0.1 rotation
    //    sends the seam neighborhood to hue ~0.1.  This rejects an implementation
    //    which is smooth at the seam but clamps (e.g. returns ~0 on both sides) or
    //    otherwise maps to the wrong hue: the circular distance to the
    //    parameter-derived expected hue would then be large even though the output
    //    looked smooth.
    OCIO_CHECK_CLOSE(HueCircularDistance(hueRight, 0.10f), 0.f, kSeamTol);
    OCIO_CHECK_CLOSE(HueCircularDistance(hueLeft, 0.10f), 0.f, kSeamTol);

    // Demonstrate that "smooth but wrong hue" (both sides collapsed to 0) fails.
    OCIO_CHECK_GT(HueCircularDistance(0.f, 0.10f), 0.05f);

    // 3. Interior control point: the fitted curve interpolates the edited point and
    //    still expresses a hue (the meaning is preserved, only the value changes).
    const float hueMid = kc.evalCurve(idx, 0.45f, 0.45f);
    OCIO_CHECK_CLOSE(HueCircularDistance(hueMid, 0.55f), 0.f, kInterpTol);

    // 4. Local rate (local variation) contract: the slope of a +0.1 rotation is 1,
    //    and the one-sided rates must match across the seam.  A kink or a flat
    //    clamp at the seam breaks either the magnitude or the agreement.
    const float rateRight = LocalRate(kc, idx, kSeamEps, kSeamEps, kRateDelta);
    const float rateLeft  = (kc.evalCurve(idx, 1.f - kSeamEps, 1.f - kSeamEps)
                           - kc.evalCurve(idx, 1.f - kSeamEps - kRateDelta,
                                          1.f - kSeamEps - kRateDelta)) / kRateDelta;
    OCIO_CHECK_CLOSE(rateRight, 1.f, kRateTol);
    OCIO_CHECK_CLOSE(rateLeft, 1.f, kRateTol);
    OCIO_CHECK_CLOSE(rateLeft, rateRight, kRateTol);

    // 5. Monotonicity: a valid hue remap never decreases as the input hue advances.
    //    Sample densely, unwrapping whole-turn jumps at the wrap.
    float previous = kc.evalCurve(idx, 0.f, 0.f);
    float minSlope = std::numeric_limits<float>::max();
    const unsigned numSteps = 200;
    for (unsigned i = 1; i <= numSteps; ++i)
    {
        const float x = static_cast<float>(i) / static_cast<float>(numSteps);
        const float y = kc.evalCurve(idx, x, x);
        float inc = y - previous;
        inc -= std::round(inc);  // remove whole-turn jumps at the wrap
        OCIO_CHECK_GE(inc, -kSeamTol);
        minSlope = std::min(minSlope, inc * static_cast<float>(numSteps));
        previous = y;
    }
    // Remap stays orientation-preserving (non-negative rate everywhere).
    OCIO_CHECK_GE(minSlope, -kRateTol);
}

OCIO_ADD_TEST(GradingHueCurve, periodic_seam_hue_fx_contract)
{
    // HUE_FX holds a *delta hue* signal added to the incoming hue (0 is the identity)
    // and is a periodic-0 spline.  Edit it into a constant +0.06 turn.
    auto hh  = OCIO::GradingBSplineCurve::Create({ {0.f, 0.f}, {0.9f, 0.9f} }, OCIO::HUE_HUE);
    auto hs  = OCIO::GradingBSplineCurve::Create({ {0.f, 1.f}, {0.9f, 1.f} }, OCIO::HUE_SAT);
    auto hl  = OCIO::GradingBSplineCurve::Create({ {0.f, 1.f}, {0.9f, 1.f} }, OCIO::HUE_LUM);
    auto hfx = OCIO::GradingBSplineCurve::Create(
        { {0.f, 0.06f}, {0.3f, 0.06f}, {0.6f, 0.06f}, {0.9f, 0.06f} }, OCIO::HUE_FX);

    auto curves = MakeHueCurveWith(hh, hs, hl, hfx);
    OCIO::DynamicPropertyGradingHueCurveImpl dp(curves, false);
    const auto & kc = dp.getKnotsCoefs();

    const int idx = static_cast<int>(OCIO::HUE_FX);

    // 1. The delta itself is a plain (non-hue) periodic signal, so the raw values on
    //    the two sides of the seam must be equal, not just equal modulo 1.
    const float deltaRight = kc.evalCurve(idx, kSeamEps, 0.f);
    const float deltaLeft  = kc.evalCurve(idx, 1.f - kSeamEps, 0.f);
    OCIO_CHECK_CLOSE(deltaRight, 0.06f, kSeamTol);
    OCIO_CHECK_CLOSE(deltaLeft, 0.06f, kSeamTol);
    OCIO_CHECK_CLOSE(deltaRight, deltaLeft, kSeamTol);

    // 2. Additive hue semantics: HueOut = WrapHue(HueIn + HUE_FX(HueIn)).  Across the
    //    seam the resulting hues denote the same color and match the parameter-derived
    //    expectation (0.06 near the seam).
    const float outRight = WrapHue(kSeamEps + deltaRight);
    const float outLeft  = WrapHue(1.f - kSeamEps + deltaLeft);
    OCIO_CHECK_CLOSE(HueCircularDistance(outRight, outLeft), 0.f, kSeamTol);
    OCIO_CHECK_CLOSE(HueCircularDistance(outRight, 0.06f), 0.f, kSeamTol);

    // 3. A constant delta has a zero local rate, continuous at the seam.  A non-zero
    //    rate here would mean the delta leaks into neighboring hues, i.e. it would no
    //    longer be a pure rotation.
    const float rateRight = LocalRate(kc, idx, kSeamEps, 0.f, kRateDelta);
    const float rateLeft  = (kc.evalCurve(idx, 1.f - kSeamEps, 0.f)
                           - kc.evalCurve(idx, 1.f - kSeamEps - kRateDelta, 0.f)) / kRateDelta;
    OCIO_CHECK_CLOSE(rateRight, 0.f, kRateTol);
    OCIO_CHECK_CLOSE(rateLeft, 0.f, kRateTol);
    OCIO_CHECK_CLOSE(rateLeft, rateRight, kRateTol);

    // 4. Identity convention: an all-zero HUE_FX adds no hue anywhere, including at
    //    the seam.
    auto hfxId = OCIO::GradingBSplineCurve::Create(
        { {0.f, 0.f}, {0.45f, 0.f}, {0.9f, 0.f} }, OCIO::HUE_FX);
    auto idCurves = MakeHueCurveWith(hh, hs, hl, hfxId);
    OCIO::DynamicPropertyGradingHueCurveImpl dpId(idCurves, false);
    const auto & kcId = dpId.getKnotsCoefs();
    OCIO_CHECK_CLOSE(kcId.evalCurve(idx, kSeamEps, 0.f), 0.f, kSeamTol);
    OCIO_CHECK_CLOSE(kcId.evalCurve(idx, 1.f - kSeamEps, 0.f), 0.f, kSeamTol);
}

OCIO_ADD_TEST(GradingHueCurve, periodic_seam_hue_sat_lum_contract)
{
    // HUE_SAT and HUE_LUM are hue-driven *gain* curves: periodic-1 splines (value 1
    // is the identity).  The periodic fit enforces f(x + 1) == f(x), so the gain and
    // its local rate on the two sides of the seam are the same.  Use a periodic bump
    // whose first and last control points share the same y (1.2): that shared value
    // is exactly the gain the periodic continuation takes at the seam.
    const std::initializer_list<OCIO::GradingControlPoint> bumpPts = {
        {0.00f, 1.20f}, {0.25f, 0.90f}, {0.50f, 1.00f},
        {0.75f, 1.10f}, {0.90f, 1.20f}
    };
    constexpr float seamGain = 1.20f;  // Parameter-derived expected seam gain.
    auto hs  = OCIO::GradingBSplineCurve::Create(bumpPts, OCIO::HUE_SAT);
    auto hl  = OCIO::GradingBSplineCurve::Create(bumpPts, OCIO::HUE_LUM);
    auto hh  = OCIO::GradingBSplineCurve::Create({ {0.f, 0.f}, {0.9f, 0.9f} }, OCIO::HUE_HUE);
    auto hfx = OCIO::GradingBSplineCurve::Create({ {0.f, 0.f}, {0.9f, 0.f} }, OCIO::HUE_FX);

    auto curves = MakeHueCurveWith(hh, hs, hl, hfx);
    OCIO::DynamicPropertyGradingHueCurveImpl dp(curves, false);
    const auto & kc = dp.getKnotsCoefs();

    const int satIdx = static_cast<int>(OCIO::HUE_SAT);
    const int lumIdx = static_cast<int>(OCIO::HUE_LUM);

    for (int idx : { satIdx, lumIdx })
    {
        // 1. Seam continuity of the raw periodic gain: both sides take the
        //    parameter-derived shared endpoint value.  A curve that was smooth in x
        //    but returned different (or identity-clamped) gains across the seam would
        //    fail here.
        const float gRight = kc.evalCurve(idx, kSeamEps, 1.f);
        const float gLeft  = kc.evalCurve(idx, 1.f - kSeamEps, 1.f);
        OCIO_CHECK_CLOSE(gRight, seamGain, kSeamTol);
        OCIO_CHECK_CLOSE(gLeft, seamGain, kSeamTol);
        OCIO_CHECK_CLOSE(gRight, gLeft, kSeamTol);

        // 2. Gains are non-negative scalars (a negative saturation/luma gain has no
        //    color meaning; the renderer clamps at 0).
        const unsigned numSteps = 100;
        for (unsigned i = 0; i <= numSteps; ++i)
        {
            const float x = static_cast<float>(i) / static_cast<float>(numSteps);
            OCIO_CHECK_GE(kc.evalCurve(idx, x, 1.f), 0.f);
        }

        // 3. Local rate agreement across the seam.  Periodicity requires the
        //    one-sided derivatives to be equal even though the bump changes direction
        //    elsewhere; assert agreement (and finiteness) rather than a fixed slope.
        const float rateRight = LocalRate(kc, idx, kSeamEps, 1.f, kRateDelta);
        const float rateLeft  = (kc.evalCurve(idx, 1.f - kSeamEps, 1.f)
                               - kc.evalCurve(idx, 1.f - kSeamEps - kRateDelta, 1.f)) / kRateDelta;
        OCIO_CHECK_ASSERT(std::isfinite(rateRight) && std::isfinite(rateLeft));
        OCIO_CHECK_CLOSE(rateLeft, rateRight, kRateTol);

        // 4. The fitted curve honors the edited control points (result consistent
        //    with the curve parameters).
        for (const auto & pt : bumpPts)
        {
            OCIO_CHECK_CLOSE(kc.evalCurve(idx, pt.m_x, 1.f), pt.m_y, kInterpTol);
        }
    }

    // 5. Independent meaning: give HUE_SAT and HUE_LUM different shapes and confirm
    //    each slot evaluates only its own curve.  A shared-buffer or wrong-index bug
    //    would make these equal.
    auto hsOther = OCIO::GradingBSplineCurve::Create(
        { {0.f, 1.5f}, {0.45f, 0.7f}, {0.9f, 1.2f} }, OCIO::HUE_SAT);
    auto hlOther = OCIO::GradingBSplineCurve::Create(
        { {0.f, 0.8f}, {0.45f, 1.6f}, {0.9f, 0.9f} }, OCIO::HUE_LUM);
    auto otherCurves = MakeHueCurveWith(hh, hsOther, hlOther, hfx);
    OCIO::DynamicPropertyGradingHueCurveImpl dpOther(otherCurves, false);
    const auto & kcOther = dpOther.getKnotsCoefs();
    OCIO_CHECK_ASSERT(std::fabs(kcOther.evalCurve(satIdx, 0.45f, 1.f)
                              - kcOther.evalCurve(lumIdx, 0.45f, 1.f)) > 0.1f);

    // 6. Identity convention: an all-ones periodic-1 curve returns 1 at the seam and
    //    everywhere else.
    auto hsId = OCIO::GradingBSplineCurve::Create(
        { {0.f, 1.f}, {0.45f, 1.f}, {0.9f, 1.f} }, OCIO::HUE_SAT);
    auto hlId = OCIO::GradingBSplineCurve::Create(
        { {0.f, 1.f}, {0.45f, 1.f}, {0.9f, 1.f} }, OCIO::HUE_LUM);
    auto idCurves = MakeHueCurveWith(hh, hsId, hlId, hfx);
    OCIO::DynamicPropertyGradingHueCurveImpl dpId(idCurves, false);
    const auto & kcId = dpId.getKnotsCoefs();
    for (float x : { kSeamEps, 0.37f, 1.f - kSeamEps })
    {
        OCIO_CHECK_CLOSE(kcId.evalCurve(satIdx, x, 1.f), 1.f, kSeamTol);
        OCIO_CHECK_CLOSE(kcId.evalCurve(lumIdx, x, 1.f), 1.f, kSeamTol);
    }
}

OCIO_ADD_TEST(GradingHueCurve, periodic_inverse_hue_recovery)
{
    // The inverse hue evaluation (used by the reverse renderer) must recover the
    // original hue across the seam, judged on the hue wheel rather than on raw floats.
    auto hh = OCIO::GradingBSplineCurve::Create(
        { {0.00f, 0.10f}, {0.45f, 0.55f}, {0.90f, 1.00f} }, OCIO::HUE_HUE);
    auto hs  = OCIO::GradingBSplineCurve::Create({ {0.f, 1.f}, {0.9f, 1.f} }, OCIO::HUE_SAT);
    auto hl  = OCIO::GradingBSplineCurve::Create({ {0.f, 1.f}, {0.9f, 1.f} }, OCIO::HUE_LUM);
    auto hfx = OCIO::GradingBSplineCurve::Create(
        { {0.f, 0.05f}, {0.45f, 0.05f}, {0.9f, 0.05f} }, OCIO::HUE_FX);

    auto curves = MakeHueCurveWith(hh, hs, hl, hfx);
    OCIO::DynamicPropertyGradingHueCurveImpl dp(curves, false);
    const auto & kc = dp.getKnotsCoefs();

    // HUE_HUE forward then reverse, at hues on both sides of the seam.
    for (float hueIn : { kSeamEps, 0.25f, 0.75f, 1.f - kSeamEps })
    {
        const float hueMapped = kc.evalCurve(static_cast<int>(OCIO::HUE_HUE),
                                             hueIn, hueIn);
        const float hueRecovered = kc.evalCurveRevHue(static_cast<int>(OCIO::HUE_HUE),
                                                      hueMapped);
        OCIO_CHECK_CLOSE(HueCircularDistance(hueRecovered, hueIn), 0.f, kSeamTol);
    }

    // HUE_FX forward (additive) then reverse, at the seam.  The forward mapping is
    // HueIn + delta; invert it and confirm we return to HueIn.
    for (float hueIn : { kSeamEps, 1.f - kSeamEps })
    {
        const float delta = kc.evalCurve(static_cast<int>(OCIO::HUE_FX), hueIn, 0.f);
        const float hueOut = WrapHue(hueIn + delta);
        const float hueRecovered =
            WrapHue(kc.evalCurveRevHue(static_cast<int>(OCIO::HUE_FX), hueOut));
        OCIO_CHECK_CLOSE(HueCircularDistance(hueRecovered, hueIn), 0.f, kSeamTol);
    }
}
