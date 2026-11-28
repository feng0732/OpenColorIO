// SPDX-License-Identifier: BSD-3-Clause
// Copyright Contributors to the OpenColorIO Project.


#include <algorithm>
#include <array>
#include <cmath>
#include <initializer_list>

#include "DynamicProperty.h"
#include "ops/gradinghuecurve/GradingHueCurveOpCPU.cpp"

#include "testutils/UnitTest.h"
#include "utils/StringUtils.h"

namespace OCIO = OCIO_NAMESPACE;

namespace
{
void ValidateImage(const float * expected, const float * res, long numPix, unsigned line)
{
    static constexpr float error = 2e-5f;

    for (long i = 0; i < numPix; ++i)
    {
        for (long j = 0; j < 4; ++j)
        {
            if (OCIO::IsNan(expected[i * 4 + j]))
            {
                OCIO_CHECK_ASSERT(OCIO::IsNan(res[i * 4 + j]));
            }
            else if (expected[i * 4 + j] != res[i * 4 + j])
            {
                OCIO_CHECK_CLOSE_FROM(expected[i * 4 + j], res[i * 4 + j], error, line);
            }
        }
    }
}
}  // anon

OCIO_ADD_TEST(GradingHueCurveOpCPU, identity)
{
    constexpr long numPixels = 9;
    const float qnan = std::numeric_limits<float>::quiet_NaN();
    const float inf = std::numeric_limits<float>::infinity();
    const float image[4 * numPixels] = { -0.50f, -0.25f, 0.50f, 0.0f,
                                          0.75f,  1.00f, 1.25f, 1.0f,
                                          1.25f,  1.50f, 1.75f, 0.0f,
                                          0.0f,   0.0f,  0.0f, qnan,
                                          0.0f,   0.0f,  0.0f,  inf,
                                          0.0f,   0.0f,  0.0f, -inf };

    const float expected[4 * numPixels] = { -0.50f, -0.25f, 0.50f, 0.0f,
                                             0.75f,  1.00f, 1.25f, 1.0f,
                                             1.25f,  1.50f, 1.75f, 0.0f,
                                             0.0f,   0.0f,  0.0f, qnan,
                                             0.0f,   0.0f,  0.0f,  inf,
                                             0.0f,   0.0f,  0.0f, -inf };

    // TODO: Nan/Inf handling

    float res[4 * numPixels]{ 0.f };

    auto gc = std::make_shared<OCIO::GradingHueCurveOpData>(OCIO::GRADING_LIN);
    OCIO::ConstOpCPURcPtr op;
    OCIO::ConstGradingHueCurveOpDataRcPtr gcc = gc;
    OCIO_CHECK_NO_THROW(op = OCIO::GetGradingHueCurveCPURenderer(gcc));
    OCIO_CHECK_ASSERT(op);

    // Check that the right OpCPU is created. Check that class name contains CurveFwdOp.
    {
        const OCIO::OpCPU & c = *op;
        std::string typeName = typeid(c).name();
        OCIO_CHECK_NE(std::string::npos, StringUtils::Find(typeName, "CurveFwdOp"));
    }
    OCIO_CHECK_NO_THROW(op->apply(image, res, numPixels));
    ValidateImage(expected, res, numPixels, __LINE__);

    gc->setDirection(OCIO::TRANSFORM_DIR_INVERSE);
    OCIO_CHECK_NO_THROW(op = OCIO::GetGradingHueCurveCPURenderer(gcc));
    OCIO_CHECK_ASSERT(op);

    // Check that the right OpCPU is created. Check that class name contains CurveRevOp.
    {
        const OCIO::OpCPU & c = *op;
        std::string typeName = typeid(c).name();
        OCIO_CHECK_NE(std::string::npos, StringUtils::Find(typeName, "CurveRevOp"));
    }
    OCIO_CHECK_NO_THROW(op->apply(image, res, numPixels));
    ValidateImage(expected, res, numPixels, __LINE__);
}

OCIO_ADD_TEST(GradingHueCurveOpCPU, log_identity)
{
    // Identity curves (for log or video) that are different from the default curves.
    auto hh = OCIO::GradingBSplineCurve::Create(
        { {0.f, 0.f}, {0.1f, 0.1f}, {0.2f, 0.2f}, {0.4f, 0.4f}, {0.6f, 0.6f}, {0.8f, 0.8f} },
        OCIO::HUE_HUE);
    auto hs = OCIO::GradingBSplineCurve::Create(
        { {0.f, 1.f}, {0.1f, 1.f}, {0.2f, 1.f}, {0.4f, 1.f}, {0.6f, 1.f}, {0.8f, 1.f} },
        OCIO::HUE_SAT);
    auto hl = OCIO::GradingBSplineCurve::Create(
        { {0.f, 1.f}, {0.1f, 1.f}, {0.2f, 1.f}, {0.4f, 1.f}, {0.6f, 1.f}, {0.8f, 1.f} },
        OCIO::HUE_LUM);
    auto ls = OCIO::GradingBSplineCurve::Create(
        { {0.f, 1.f}, {1.f, 1.f} }, 
        OCIO::LUM_SAT);
    auto ss = OCIO::GradingBSplineCurve::Create(
        { {0.f, 0.f}, {0.25f, 0.25f}, {1.f, 1.f} },
        OCIO::SAT_SAT);
    auto ll = OCIO::GradingBSplineCurve::Create(
        { {0.f, 0.f}, {0.25f, 0.25f}, {0.5f, 0.5f}, {1.f, 1.f} },
        OCIO::LUM_LUM);
    auto sl = OCIO::GradingBSplineCurve::Create(
        { {0.f, 1.f}, {0.25f, 1.f}, {0.5f, 1.f}, {1.f, 1.f} },
        OCIO::SAT_LUM);
    auto hfx = OCIO::GradingBSplineCurve::Create(
        { {0.f, 0.f}, {0.1f, 0.f}, {0.2f, 0.f}, {0.4f, 0.f}, {0.6f, 0.f}, {0.8f, 0.f} },
        OCIO::HUE_FX);

    auto gc = std::make_shared<OCIO::GradingHueCurveOpData>(OCIO::GRADING_LOG, 
        hh, hs, hl, ls, ss, ll, sl, hfx);
    OCIO::ConstOpCPURcPtr op;
    OCIO::ConstGradingHueCurveOpDataRcPtr gcc = gc;
    OCIO_CHECK_NO_THROW(op = OCIO::GetGradingHueCurveCPURenderer(gcc));
    OCIO_CHECK_ASSERT(op);

    constexpr long num_samples = 2;
    float res[4 * num_samples]{ 0.f };

    constexpr float input_32f[] = {
        -0.2f, 0.2f, 0.5f, 0.0f,
         0.8f, 1.0f, 2.0f, 0.5f };

    constexpr float expected_32f[] = {
        -0.2f, 0.2f, 0.5f, 0.0f,
         0.8f, 1.0f, 2.0f, 0.5f };

    // Test in forward direction.

    OCIO_CHECK_NO_THROW(op->apply(input_32f, res, num_samples));
    ValidateImage(expected_32f, res, num_samples, __LINE__);

    // Test in inverse direction.

    gc->setDirection(OCIO::TRANSFORM_DIR_INVERSE);

    OCIO_CHECK_NO_THROW(op = OCIO::GetGradingHueCurveCPURenderer(gcc));
    OCIO_CHECK_ASSERT(op);
    OCIO_CHECK_NO_THROW(op->apply(expected_32f, res, num_samples));
    ValidateImage(input_32f, res, num_samples, __LINE__);
}

OCIO_ADD_TEST(GradingHueCurveOpCPU, hh_hfx_curves)
{
    // Validate that the hue curves round-trip.

    // Identity curves.
    auto hs = OCIO::GradingBSplineCurve::Create({ {0.f, 1.f}, {0.9f, 1.f} }, OCIO::HUE_SAT);
    auto hl = OCIO::GradingBSplineCurve::Create({ {0.f, 1.f}, {0.9f, 1.f} }, OCIO::HUE_LUM);
    auto ls = OCIO::GradingBSplineCurve::Create({ {0.f, 1.f}, {0.9f, 1.f} }, OCIO::LUM_SAT);
    auto ss = OCIO::GradingBSplineCurve::Create({ {0.f, 0.f}, {0.9f, 0.9f} }, OCIO::SAT_SAT);
    auto ll = OCIO::GradingBSplineCurve::Create({ {0.f, 0.f}, {0.9f, 0.9f} }, OCIO::LUM_LUM);
    auto sl = OCIO::GradingBSplineCurve::Create({ {0.f, 1.f}, {0.9f, 1.f} }, OCIO::SAT_LUM);

    // Set hh and hfx to non-identities.
    auto hh = OCIO::GradingBSplineCurve::Create(
        { {0.05f, 0.15f}, {0.2f, 0.3f}, {0.35f, 0.4f}, {0.45f, 0.45f}, {0.6f, 0.7f}, {0.8f, 0.85f} },
        OCIO::HUE_HUE);
    auto hfx = OCIO::GradingBSplineCurve::Create(
        { {0.2f, 0.05f}, {0.4f, -0.09f}, {0.6f, -0.2f}, { 0.8f, 0.05f}, {0.99f, -0.02f} },
        OCIO::HUE_FX);

    auto gc = std::make_shared<OCIO::GradingHueCurveOpData>(OCIO::GRADING_LOG, 
        hh, hs, hl, ls, ss, ll, sl, hfx);
    OCIO::ConstOpCPURcPtr op;
    OCIO::ConstGradingHueCurveOpDataRcPtr gcc = gc;
    OCIO_CHECK_NO_THROW(op = OCIO::GetGradingHueCurveCPURenderer(gcc));
    OCIO_CHECK_ASSERT(op);

    constexpr long num_samples = 4;
    float res[4 * num_samples]{ 0.f };

    const float input_32f[] = {
    0.1f, 0.5f, 0.7f, 0.0f,
    0.6f, 0.9f, 0.8f, 0.5f,
    0.4f, 0.35f, 0.3f, 0.f,
    0.0f, 0.0f, 0.0f, 1.0f
    };

    const float expected_32f[] = {
    0.3984785676f,  0.3790940642f,  1.0187726020f,  0.0f,
    0.6117081642f,  0.8883015513f,  0.8814064860f,  0.5f,
    0.3847683966f,  0.3567464352f,  0.2780219615f,  0.0f,
    0.0f, 0.0f, 0.0f, 1.0f
    }; 

    // Test in forward direction.

    OCIO_CHECK_NO_THROW(op->apply(input_32f, res, num_samples));
    ValidateImage(expected_32f, res, num_samples, __LINE__);

    // Test in inverse direction.

    gc->setDirection(OCIO::TRANSFORM_DIR_INVERSE);

    OCIO_CHECK_NO_THROW(op = OCIO::GetGradingHueCurveCPURenderer(gcc));
    OCIO_CHECK_ASSERT(op);
    OCIO_CHECK_NO_THROW(op->apply(res, res, num_samples));
    ValidateImage(input_32f, res, num_samples, __LINE__);
}

OCIO_ADD_TEST(GradingHueCurveOpCPU_1, log_all_curves)
{
    // All curves are non-identities.
    auto hh = OCIO::GradingBSplineCurve::Create(
        { {0.05f, 0.15f}, {0.2f, 0.3f}, {0.35f, 0.4f}, {0.45f, 0.45f}, {0.6f, 0.7f}, {0.8f, 0.85f} },
        OCIO::HUE_HUE);
    auto hs = OCIO::GradingBSplineCurve::Create(
        { {-0.1f, 1.2f}, {0.2f, 0.7f}, {0.4f, 1.5f}, {0.5f, 0.5f}, {0.6f, 1.4f}, {0.8f, 0.7f} }, 
        OCIO::HUE_SAT);
    auto hl = OCIO::GradingBSplineCurve::Create(
        { {0.1f, 1.5f}, {0.2f, 0.7f}, {0.4f, 1.4f}, {0.5f, 0.8f}, {0.8f, 0.5f} }, 
        OCIO::HUE_LUM);
    auto ls = OCIO::GradingBSplineCurve::Create(
        { {0.05f, 1.5f}, {0.5f, 0.9f}, {1.1f, 1.4f} }, 
        OCIO::LUM_SAT);
    auto ss = OCIO::GradingBSplineCurve::Create(
        { {0.f, 0.1f}, {0.5f, 0.45f}, {1.f, 1.1f} },
        OCIO::SAT_SAT);
    auto ll = OCIO::GradingBSplineCurve::Create(
        { {-0.02f, -0.04f}, {0.2f, 0.1f}, {0.8f, 0.95f}, {1.1f, 1.2f} },
        OCIO::LUM_LUM);
    auto sl = OCIO::GradingBSplineCurve::Create(
        { {0.f, 1.2f}, {0.6f, 0.8f}, {0.9f, 1.1f} },
        OCIO::SAT_LUM);
    auto hfx = OCIO::GradingBSplineCurve::Create(
        { {0.2f, 0.05f}, {0.4f, -0.09f}, {0.6f, -0.2f}, { 0.8f, 0.05f}, {0.99f, -0.02f} }, 
        OCIO::HUE_FX);

    auto gc = std::make_shared<OCIO::GradingHueCurveOpData>(OCIO::GRADING_LOG, 
        hh, hs, hl, ls, ss, ll, sl, hfx);
    OCIO::ConstOpCPURcPtr op;
    OCIO::ConstGradingHueCurveOpDataRcPtr gcc = gc;
    OCIO_CHECK_NO_THROW(op = OCIO::GetGradingHueCurveCPURenderer(gcc));
    OCIO_CHECK_ASSERT(op);

    constexpr long num_samples = 5;
    float res[4 * num_samples]{ 0.f };

    const float input_32f[] = {
    0.1f, 0.5f, 0.7f, 0.0f,
    0.6f, 0.9f, 0.8f, 0.5f,
    0.4f, 0.35f,0.3f, 0.f,
    0.4f,-0.2f,-0.05f, 0.f,    
    0.0f, 0.0f, 0.0f, 1.0f
    };

    const float expected_32f[] = {
    0.651269494808f,  0.630018105394f,  1.331314732772f,  0.0f,
    0.787401154155f,  1.286561695129f,  1.274118545611f,  0.5f, 
    0.317389674917f,  0.297787779440f,  0.242718507572f,  0.0f,
    0.830653473122f,  0.449246419743f, -0.173027078802f,  0.0f,
    0.004989255546f, -0.033773428950f, -0.019725339077f,  1.0f
    }; 

    // Test in forward direction.

    OCIO_CHECK_NO_THROW(op->apply(input_32f, res, num_samples));
    ValidateImage(expected_32f, res, num_samples, __LINE__);

    // Test in inverse direction.

    gc->setDirection(OCIO::TRANSFORM_DIR_INVERSE);

    OCIO_CHECK_NO_THROW(op = OCIO::GetGradingHueCurveCPURenderer(gcc));
    OCIO_CHECK_ASSERT(op);
    OCIO_CHECK_NO_THROW(op->apply(res, res, num_samples));
    ValidateImage(input_32f, res, num_samples, __LINE__);
}

OCIO_ADD_TEST(GradingHueCurveOpCPU, lin_all_curves)
{
    // All curves are non-identities.
    auto hh = OCIO::GradingBSplineCurve::Create(
        { {0.05f, 0.15f}, {0.2f, 0.3f}, {0.35f, 0.4f}, {0.45f, 0.45f}, {0.6f, 0.7f}, {0.8f, 0.85f} },
        OCIO::HUE_HUE);
    auto hs = OCIO::GradingBSplineCurve::Create(
        { {-0.1f, 1.2f}, {0.2f, 0.7f}, {0.4f, 1.5f}, {0.5f, 0.5f}, {0.6f, 1.4f}, {0.8f, 0.7f} }, 
        OCIO::HUE_SAT);
    auto hl = OCIO::GradingBSplineCurve::Create(
        { {0.1f, 1.5f}, {0.2f, 0.7f}, {0.4f, 1.4f}, {0.5f, 0.8f}, {0.8f, 0.5f} }, 
        OCIO::HUE_LUM);
    auto ss = OCIO::GradingBSplineCurve::Create(
        { {0.f, 0.1f}, {0.5f, 0.45f}, {1.f, 1.1f} },
        OCIO::SAT_SAT);
    auto sl = OCIO::GradingBSplineCurve::Create(
        { {0.f, 1.2f}, {0.6f, 0.8f}, {0.9f, 1.1f} },
        OCIO::SAT_LUM);
    auto hfx = OCIO::GradingBSplineCurve::Create(
        { {0.2f, 0.05f}, {0.4f, -0.09f}, {0.6f, -0.2f}, { 0.8f, 0.05f}, {0.99f, -0.02f} }, 
        OCIO::HUE_FX);
    // Adjust these two, relative to previous test, to work in f-stops.
    auto ls = OCIO::GradingBSplineCurve::Create(
        { {-6.f, 0.9f}, {-3.f, 0.8f}, {0.f, 1.2f}, {2.f, 1.f}, {4.f, 0.6f}, {6.f, 0.55f} }, 
        OCIO::LUM_SAT);
    auto ll = OCIO::GradingBSplineCurve::Create(
        { {-8.f, -7.f}, {-2.f, -3.f}, {2.f, 3.5f}, {8.f, 7.f} },
        OCIO::LUM_LUM);

    auto gc = std::make_shared<OCIO::GradingHueCurveOpData>(OCIO::GRADING_LIN, 
        hh, hs, hl, ls, ss, ll, sl, hfx);
    OCIO::ConstOpCPURcPtr op;
    OCIO::ConstGradingHueCurveOpDataRcPtr gcc = gc;
    OCIO_CHECK_NO_THROW(op = OCIO::GetGradingHueCurveCPURenderer(gcc));
    OCIO_CHECK_ASSERT(op);

    constexpr long num_samples = 5;
    float res[4 * num_samples]{ 0.f };

    const float input_32f[] = {
    0.1f, 0.5f, 0.7f, 0.0f,
    0.6f, 0.9f, 0.8f, 0.5f,
    2.4f, 2.35f, 2.3f, 0.f,
    0.4f, 0.2f, -0.05f, 0.f,
    0.0f, 0.0f, 0.0f, 1.0f
    };

    const float expected_32f[] = {
    0.527229344453f,  0.490778616791f,  1.693653961874f,  0.f,
    1.253512415394f,  2.240034381083f,  2.215442212203f,  0.5f,
    6.983003751281f,  6.772174817271f,  6.179875164501f,  0.f,
    0.527554073346f,  0.360480028655f, -0.135388205576f,  0.f,
    0.011308048228f, -0.001711436982f,  0.003006990049f,  1.f
    }; 

    // Test in forward direction.

    OCIO_CHECK_NO_THROW(op->apply(input_32f, res, num_samples));
    ValidateImage(expected_32f, res, num_samples, __LINE__);

    // Test in inverse direction.

    gc->setDirection(OCIO::TRANSFORM_DIR_INVERSE);

    OCIO_CHECK_NO_THROW(op = OCIO::GetGradingHueCurveCPURenderer(gcc));
    OCIO_CHECK_ASSERT(op);
    OCIO_CHECK_NO_THROW(op->apply(res, res, num_samples));
    ValidateImage(input_32f, res, num_samples, __LINE__);
}

OCIO_ADD_TEST(GradingHueCurveOpCPU, draw_curve_only)
{
    auto gc = std::make_shared<OCIO::GradingHueCurveOpData>(OCIO::GRADING_LOG);

    auto val = gc->getValue()->createEditableCopy();
    auto spline = val->getCurve(OCIO::HUE_SAT);
    spline->getControlPoint(1) = OCIO::GradingControlPoint(0.15f, 1.4f);
    OCIO_CHECK_ASSERT(!val->isIdentity());

    // Enable drawCurveOnly mode.  This should only evaluate the HUE-SAT spline for
    // use in a user interface.
    val->setDrawCurveOnly(true);
    gc->setValue(val);

    OCIO::ConstGradingHueCurveOpDataRcPtr gcc = gc;
    OCIO::ConstOpCPURcPtr op;
    OCIO_CHECK_NO_THROW(op = OCIO::GetGradingHueCurveCPURenderer(gcc));
    OCIO_CHECK_ASSERT(op);

    constexpr long num_samples = 2;
    float res[4 * num_samples]{ 0.f };

    constexpr float input_32f[] = {
        -0.2f, 0.15f, 0.15f, 0.0f,
         0.15f, 1.0f, 2.0f, 0.5f };

    constexpr float expected_32f[] = {
         1.0f, 1.4f, 1.4f, 0.0f,
         1.4f, 1.0f, 1.0f, 0.5f };

    // Test in forward direction.

    OCIO_CHECK_NO_THROW(op->apply(input_32f, res, num_samples));
    ValidateImage(expected_32f, res, num_samples, __LINE__);

    // Test in inverse direction, which should be the same as the forward direction
    // since the direction is ignored for DrawCurveOnly mode.

    gc->setDirection(OCIO::TRANSFORM_DIR_INVERSE);

    OCIO_CHECK_NO_THROW(op = OCIO::GetGradingHueCurveCPURenderer(gcc));
    OCIO_CHECK_ASSERT(op);
    OCIO_CHECK_NO_THROW(op->apply(input_32f, res, num_samples));
    ValidateImage(expected_32f, res, num_samples, __LINE__);
}

OCIO_ADD_TEST(GradingHueCurveOpCPU, bypass_rgbtohsy)
{
    auto gc = std::make_shared<OCIO::GradingHueCurveOpData>(OCIO::GRADING_LOG);

    gc->setRGBToHSY(OCIO::HSY_TRANSFORM_NONE);

    auto val = gc->getValue()->createEditableCopy();
    auto spline = val->getCurve(OCIO::SAT_SAT);
    spline->getControlPoint(1) = OCIO::GradingControlPoint(0.4f, 0.8f);
    OCIO_CHECK_ASSERT(!val->isIdentity());
    gc->setValue(val);

    OCIO::ConstGradingHueCurveOpDataRcPtr gcc = gc;
    OCIO::ConstOpCPURcPtr op;
    OCIO_CHECK_NO_THROW(op = OCIO::GetGradingHueCurveCPURenderer(gcc));
    OCIO_CHECK_ASSERT(op);

    constexpr long num_samples = 2;
    float res[4 * num_samples]{ 0.f };

    constexpr float input_32f[] = {
         0.2f, 0.2f, -0.1f, 0.0f,
         0.1f, 0.4f,  2.0f, 0.5f };

    // Only the green channel gets processed, using the sat-sat curve.
    constexpr float expected_32f[] = {
         0.2f, 0.4475418f, -0.1f, 0.0f,
         0.1f, 0.8000000f,  2.0f, 0.5f };

    // Test in forward direction.

    OCIO_CHECK_NO_THROW(op->apply(input_32f, res, num_samples));
    ValidateImage(expected_32f, res, num_samples, __LINE__);

    // Test in inverse direction.

    gc->setDirection(OCIO::TRANSFORM_DIR_INVERSE);

    OCIO_CHECK_NO_THROW(op = OCIO::GetGradingHueCurveCPURenderer(gcc));
    OCIO_CHECK_ASSERT(op);
    OCIO_CHECK_NO_THROW(op->apply(res, res, num_samples));
    ValidateImage(input_32f, res, num_samples, __LINE__);
}

namespace
{

// Periodic grading contract helpers for the CPU renderer.  The expectations are
// derived from the curve parameters (the fitted knots and coefficients that the
// renderer itself evaluates) and from the independent meaning of each curve, not
// from golden pixel tables.  Hues are compared on the hue wheel (circular distance),
// so a result that is numerically smooth across the 0/1 seam but lands on the wrong
// hue is still rejected.

constexpr float kPeriodicSeamEps   = 1e-4f;
constexpr float kPeriodicRateDelta = 1e-3f;
constexpr float kPeriodicSeamTol   = 2e-3f;
constexpr float kPeriodicPixelTol  = 2e-5f;
constexpr float kPeriodicRgbTol    = 1e-5f;

float PeriodicWrapHue(float h)
{
    return h - std::floor(h);
}

float PeriodicHueCircularDistance(float a, float b)
{
    const float d = std::fabs(PeriodicWrapHue(a) - PeriodicWrapHue(b));
    return std::min(d, 1.f - d);
}

// Apply the renderer to one RGBA pixel and return the result.
std::array<float, 4> PeriodicApplyPixel(const OCIO::ConstOpCPURcPtr & op,
                                        const std::array<float, 4> & pixel)
{
    std::array<float, 4> out = pixel;
    op->apply(out.data(), out.data(), 1L);
    return out;
}

// Identity curves for every slot except the ones the test edits explicitly.
void PeriodicAddIdentityCurves(OCIO::GradingBSplineCurveRcPtr & hh,
                               OCIO::GradingBSplineCurveRcPtr & hs,
                               OCIO::GradingBSplineCurveRcPtr & hl,
                               OCIO::GradingBSplineCurveRcPtr & ls,
                               OCIO::GradingBSplineCurveRcPtr & ss,
                               OCIO::GradingBSplineCurveRcPtr & ll,
                               OCIO::GradingBSplineCurveRcPtr & sl,
                               OCIO::GradingBSplineCurveRcPtr & hfx)
{
    hh  = OCIO::GradingBSplineCurve::Create({ {0.f, 0.f}, {0.9f, 0.9f} }, OCIO::HUE_HUE);
    hs  = OCIO::GradingBSplineCurve::Create({ {0.f, 1.f}, {0.9f, 1.f} }, OCIO::HUE_SAT);
    hl  = OCIO::GradingBSplineCurve::Create({ {0.f, 1.f}, {0.9f, 1.f} }, OCIO::HUE_LUM);
    ls  = OCIO::GradingBSplineCurve::Create({ {0.f, 1.f}, {1.f, 1.f} }, OCIO::LUM_SAT);
    ss  = OCIO::GradingBSplineCurve::Create({ {0.f, 0.f}, {0.9f, 0.9f} }, OCIO::SAT_SAT);
    ll  = OCIO::GradingBSplineCurve::Create({ {0.f, 0.f}, {0.9f, 0.9f} }, OCIO::LUM_LUM);
    sl  = OCIO::GradingBSplineCurve::Create({ {0.f, 1.f}, {0.9f, 1.f} }, OCIO::SAT_LUM);
    hfx = OCIO::GradingBSplineCurve::Create({ {0.f, 0.f}, {0.9f, 0.f} }, OCIO::HUE_FX);
}

// Build a forward renderer in HSY_TRANSFORM_NONE mode, so the pixels are interpreted
// directly as (hue, saturation, luma, alpha) and hue curve behavior can be checked
// against the curve parameters without an RGB-to-HSY conversion.
OCIO::ConstOpCPURcPtr PeriodicBuildNoneRenderer(OCIO::ConstGradingBSplineCurveRcPtr hh,
                                                OCIO::ConstGradingBSplineCurveRcPtr hs,
                                                OCIO::ConstGradingBSplineCurveRcPtr hl,
                                                OCIO::ConstGradingBSplineCurveRcPtr ls,
                                                OCIO::ConstGradingBSplineCurveRcPtr ss,
                                                OCIO::ConstGradingBSplineCurveRcPtr ll,
                                                OCIO::ConstGradingBSplineCurveRcPtr sl,
                                                OCIO::ConstGradingBSplineCurveRcPtr hfx)
{
    auto gc = std::make_shared<OCIO::GradingHueCurveOpData>(
        OCIO::GRADING_VIDEO, hh, hs, hl, ls, ss, ll, sl, hfx);
    gc->setRGBToHSY(OCIO::HSY_TRANSFORM_NONE);
    OCIO::ConstGradingHueCurveOpDataRcPtr gcc = gc;
    OCIO::ConstOpCPURcPtr op = OCIO::GetGradingHueCurveCPURenderer(gcc);
    OCIO_REQUIRE_ASSERT(op);
    return op;
}

}  // anon

OCIO_ADD_TEST(GradingHueCurveOpCPU, periodic_hue_hue_seam_remap)
{
    // HUE_HUE edited into a constant +0.1 hue rotation.  With HSY_TRANSFORM_NONE the
    // renderer output hue is WrapHue(HUE_HUE(hue)); saturation and luma are untouched
    // by a hue-only curve.
    OCIO::GradingBSplineCurveRcPtr hh, hs, hl, ls, ss, ll, sl, hfx;
    PeriodicAddIdentityCurves(hh, hs, hl, ls, ss, ll, sl, hfx);
    hh = OCIO::GradingBSplineCurve::Create(
        { {0.00f, 0.10f}, {0.45f, 0.55f}, {0.90f, 1.00f} }, OCIO::HUE_HUE);

    auto gc = std::make_shared<OCIO::GradingHueCurveOpData>(
        OCIO::GRADING_VIDEO, hh, hs, hl, ls, ss, ll, sl, hfx);
    gc->setRGBToHSY(OCIO::HSY_TRANSFORM_NONE);
    const auto & kc = gc->getDynamicPropertyInternal()->getKnotsCoefs();
    OCIO::ConstGradingHueCurveOpDataRcPtr gcc = gc;
    OCIO::ConstOpCPURcPtr op;
    OCIO_CHECK_NO_THROW(op = OCIO::GetGradingHueCurveCPURenderer(gcc));

    const float sat = 0.5f;
    const float lum = 0.4f;
    const auto right = PeriodicApplyPixel(op, { kPeriodicSeamEps, sat, lum, 1.f });
    const auto left  = PeriodicApplyPixel(op, { 1.f - kPeriodicSeamEps, sat, lum, 1.f });

    // 1. Same periodic color on both sides of the seam.
    OCIO_CHECK_CLOSE(PeriodicHueCircularDistance(right[0], left[0]), 0.f, kPeriodicSeamTol);

    // 2. The mapped hue must be the one expressed by the curve parameters: a +0.1
    //    rotation sends the seam to hue ~0.1.  This rejects a smooth-but-wrong
    //    implementation (e.g. clamping both sides to hue 0).
    const float expectedHue =
        PeriodicWrapHue(kc.evalCurve(static_cast<int>(OCIO::HUE_HUE),
                                     kPeriodicSeamEps, kPeriodicSeamEps));
    OCIO_CHECK_CLOSE(PeriodicHueCircularDistance(right[0], expectedHue), 0.f, kPeriodicPixelTol);
    OCIO_CHECK_CLOSE(PeriodicHueCircularDistance(left[0], 0.10f), 0.f, kPeriodicSeamTol);
    OCIO_CHECK_GT(PeriodicHueCircularDistance(0.f, 0.10f), 0.05f);

    // 3. Hue-only remap preserves saturation and luma and wraps the hue to [0, 1).
    OCIO_CHECK_CLOSE(right[1], sat, kPeriodicPixelTol);
    OCIO_CHECK_CLOSE(right[2], lum, kPeriodicPixelTol);
    OCIO_CHECK_CLOSE(left[1], sat, kPeriodicPixelTol);
    OCIO_CHECK_CLOSE(left[2], lum, kPeriodicPixelTol);
    OCIO_CHECK_GE(right[0], 0.f);
    OCIO_CHECK_LT(right[0], 1.f);
    OCIO_CHECK_GE(left[0], 0.f);
    OCIO_CHECK_LT(left[0], 1.f);

    // 4. Local rate: the finite-difference hue slope on each side of the seam is 1
    //    (a pure rotation) and the two one-sided rates agree.
    const auto rPlus = PeriodicApplyPixel(op,
        { kPeriodicSeamEps + kPeriodicRateDelta, sat, lum, 1.f });
    const auto lMinus = PeriodicApplyPixel(op,
        { 1.f - kPeriodicSeamEps - kPeriodicRateDelta, sat, lum, 1.f });
    const float rateRight =
        (PeriodicWrapHue(rPlus[0]) - PeriodicWrapHue(right[0])) / kPeriodicRateDelta;
    const float rateLeft =
        (PeriodicWrapHue(left[0]) - PeriodicWrapHue(lMinus[0])) / kPeriodicRateDelta;
    OCIO_CHECK_CLOSE(rateRight, 1.f, kPeriodicSeamTol);
    OCIO_CHECK_CLOSE(rateLeft, 1.f, kPeriodicSeamTol);
    OCIO_CHECK_CLOSE(rateLeft, rateRight, kPeriodicSeamTol);
}

OCIO_ADD_TEST(GradingHueCurveOpCPU, periodic_hue_driven_sat_lum_independence)
{
    // Hue-driven saturation and luma gains are periodic-1 curves that keep their own
    // meaning: HUE_SAT scales only saturation and HUE_LUM scales only luma.  Use
    // saturation 1 so the renderer's low-saturation limiter is the identity and the
    // luma formula stays a direct function of the curve gain.
    OCIO::GradingBSplineCurveRcPtr hh, hs, hl, ls, ss, ll, sl, hfx;
    PeriodicAddIdentityCurves(hh, hs, hl, ls, ss, ll, sl, hfx);

    const std::initializer_list<OCIO::GradingControlPoint> satPts = {
        { -0.05f, 1.50f }, { 0.20f, 0.80f }, { 0.50f, 1.00f }, { 0.80f, 1.20f }
    };
    const std::initializer_list<OCIO::GradingControlPoint> lumPts = {
        { 0.00f, 1.30f }, { 0.50f, 0.90f }, { 0.90f, 1.30f }
    };
    hs = OCIO::GradingBSplineCurve::Create(satPts, OCIO::HUE_SAT);
    hl = OCIO::GradingBSplineCurve::Create(lumPts, OCIO::HUE_LUM);

    auto gc = std::make_shared<OCIO::GradingHueCurveOpData>(
        OCIO::GRADING_VIDEO, hh, hs, hl, ls, ss, ll, sl, hfx);
    gc->setRGBToHSY(OCIO::HSY_TRANSFORM_NONE);
    const auto & kc = gc->getDynamicPropertyInternal()->getKnotsCoefs();
    OCIO::ConstGradingHueCurveOpDataRcPtr gcc = gc;
    OCIO::ConstOpCPURcPtr op;
    OCIO_CHECK_NO_THROW(op = OCIO::GetGradingHueCurveCPURenderer(gcc));

    const float sat = 1.f;
    const float lum = 0.4f;
    const auto right = PeriodicApplyPixel(op, { kPeriodicSeamEps, sat, lum, 1.f });
    const auto left  = PeriodicApplyPixel(op, { 1.f - kPeriodicSeamEps, sat, lum, 1.f });

    // 1. HUE_SAT: periodic gain matches on both seam sides and equals the value
    //    derived from the fitted curve.  Hue and luma are unchanged.
    const float satGainR = kc.evalCurve(static_cast<int>(OCIO::HUE_SAT),
                                        kPeriodicSeamEps, 1.f);
    const float satGainL = kc.evalCurve(static_cast<int>(OCIO::HUE_SAT),
                                        1.f - kPeriodicSeamEps, 1.f);
    OCIO_CHECK_CLOSE(satGainR, satGainL, kPeriodicSeamTol);
    OCIO_CHECK_CLOSE(right[1], std::max(0.f, satGainR) * sat, kPeriodicPixelTol);
    OCIO_CHECK_CLOSE(left[1], std::max(0.f, satGainL) * sat, kPeriodicPixelTol);
    OCIO_CHECK_CLOSE(PeriodicHueCircularDistance(right[0], kPeriodicSeamEps),
                     0.f, kPeriodicPixelTol);
    OCIO_CHECK_CLOSE(PeriodicHueCircularDistance(left[0], 1.f - kPeriodicSeamEps),
                     0.f, kPeriodicPixelTol);

    // 2. HUE_LUM: periodic gain matches on both seam sides.  In video style (which
    //    is not the log branch) luma is scaled multiplicatively by the gain.  At full
    //    saturation the renderer's low-saturation limiter is the identity, so the
    //    expected luma is lum * gain; derive it from the fitted curve rather than
    //    hard-coding it.
    const float lumGainR = kc.evalCurve(static_cast<int>(OCIO::HUE_LUM),
                                        kPeriodicSeamEps, 1.f);
    const float lumGainL = kc.evalCurve(static_cast<int>(OCIO::HUE_LUM),
                                        1.f - kPeriodicSeamEps, 1.f);
    OCIO_CHECK_CLOSE(lumGainR, lumGainL, kPeriodicSeamTol);
    const float expectedLumR = lum * lumGainR;
    const float expectedLumL = lum * lumGainL;
    OCIO_CHECK_CLOSE(right[2], expectedLumR, kPeriodicPixelTol);
    OCIO_CHECK_CLOSE(left[2], expectedLumL, kPeriodicPixelTol);

    // 3. Independent meaning: saturation is never driven by the luma gain and vice
    //    versa.  Both seam sides share the same saturation scaling and the same luma
    //    scaling within the fitted-spline seam tolerance (the two sides differ only
    //    by the small approximation of the periodic fit).
    OCIO_CHECK_CLOSE(right[1], left[1], kPeriodicSeamTol);
    OCIO_CHECK_CLOSE(right[2], left[2], kPeriodicSeamTol);

    // 4. Each curve acts only on its own channel.  Rebuild with only HUE_SAT edited
    //    and confirm luma is untouched, then only HUE_LUM and confirm saturation.
    OCIO::GradingBSplineCurveRcPtr hh2, hs2, hl2, ls2, ss2, ll2, sl2, hfx2;
    PeriodicAddIdentityCurves(hh2, hs2, hl2, ls2, ss2, ll2, sl2, hfx2);
    hs2 = OCIO::GradingBSplineCurve::Create(satPts, OCIO::HUE_SAT);
    auto opSat = PeriodicBuildNoneRenderer(hh2, hs2, hl2, ls2, ss2, ll2, sl2, hfx2);
    const auto satOnly = PeriodicApplyPixel(opSat, { 0.37f, sat, lum, 1.f });
    OCIO_CHECK_CLOSE(satOnly[2], lum, kPeriodicPixelTol);
    OCIO_CHECK_NE(satOnly[1], sat);

    OCIO::GradingBSplineCurveRcPtr hh3, hs3, hl3, ls3, ss3, ll3, sl3, hfx3;
    PeriodicAddIdentityCurves(hh3, hs3, hl3, ls3, ss3, ll3, sl3, hfx3);
    hl3 = OCIO::GradingBSplineCurve::Create(lumPts, OCIO::HUE_LUM);
    auto opLum = PeriodicBuildNoneRenderer(hh3, hs3, hl3, ls3, ss3, ll3, sl3, hfx3);
    const auto lumOnly = PeriodicApplyPixel(opLum, { 0.37f, sat, lum, 1.f });
    OCIO_CHECK_CLOSE(lumOnly[1], sat, kPeriodicPixelTol);
    OCIO_CHECK_NE(lumOnly[2], lum);
}

OCIO_ADD_TEST(GradingHueCurveOpCPU, periodic_hue_fx_additive_seam)
{
    // HUE_FX is a delta hue added to the incoming hue.  A constant +0.06 delta must
    // rotate every hue by the same amount, including across the seam, while leaving
    // saturation and luma unchanged.
    OCIO::GradingBSplineCurveRcPtr hh, hs, hl, ls, ss, ll, sl, hfx;
    PeriodicAddIdentityCurves(hh, hs, hl, ls, ss, ll, sl, hfx);
    constexpr float delta = 0.06f;
    hfx = OCIO::GradingBSplineCurve::Create(
        { {0.f, delta}, {0.3f, delta}, {0.6f, delta}, {0.9f, delta} }, OCIO::HUE_FX);

    auto gc = std::make_shared<OCIO::GradingHueCurveOpData>(
        OCIO::GRADING_VIDEO, hh, hs, hl, ls, ss, ll, sl, hfx);
    gc->setRGBToHSY(OCIO::HSY_TRANSFORM_NONE);
    OCIO::ConstGradingHueCurveOpDataRcPtr gcc = gc;
    OCIO::ConstOpCPURcPtr op;
    OCIO_CHECK_NO_THROW(op = OCIO::GetGradingHueCurveCPURenderer(gcc));

    const float sat = 0.7f;
    const float lum = 0.35f;
    const auto right = PeriodicApplyPixel(op, { kPeriodicSeamEps, sat, lum, 1.f });
    const auto left  = PeriodicApplyPixel(op, { 1.f - kPeriodicSeamEps, sat, lum, 1.f });

    // Additive semantics and periodic continuity.
    OCIO_CHECK_CLOSE(PeriodicHueCircularDistance(right[0], kPeriodicSeamEps + delta),
                     0.f, kPeriodicPixelTol);
    OCIO_CHECK_CLOSE(PeriodicHueCircularDistance(left[0], 1.f - kPeriodicSeamEps + delta),
                     0.f, kPeriodicPixelTol);
    OCIO_CHECK_CLOSE(PeriodicHueCircularDistance(right[0], left[0]), 0.f, kPeriodicSeamTol);
    OCIO_CHECK_GE(right[0], 0.f);
    OCIO_CHECK_LT(right[0], 1.f);

    // A pure hue rotation preserves saturation and luma.
    OCIO_CHECK_CLOSE(right[1], sat, kPeriodicPixelTol);
    OCIO_CHECK_CLOSE(right[2], lum, kPeriodicPixelTol);
    OCIO_CHECK_CLOSE(left[1], sat, kPeriodicPixelTol);
    OCIO_CHECK_CLOSE(left[2], lum, kPeriodicPixelTol);

    // Composition: applying a +0.08 delta twice is the same hue mapping as applying a
    // single +0.16 delta (both expressed through their own curve parameters).
    auto makeFxOp = [](float d)
    {
        OCIO::GradingBSplineCurveRcPtr hhA, hsA, hlA, lsA, ssA, llA, slA, hfxA;
        PeriodicAddIdentityCurves(hhA, hsA, hlA, lsA, ssA, llA, slA, hfxA);
        hfxA = OCIO::GradingBSplineCurve::Create(
            { {0.f, d}, {0.45f, d}, {0.9f, d} }, OCIO::HUE_FX);
        return PeriodicBuildNoneRenderer(hhA, hsA, hlA, lsA, ssA, llA, slA, hfxA);
    };
    auto opSmall = makeFxOp(0.08f);
    auto opDouble = makeFxOp(0.16f);
    for (float hueIn : { kPeriodicSeamEps, 0.31f, 0.63f, 1.f - kPeriodicSeamEps })
    {
        auto twice = PeriodicApplyPixel(opSmall, { hueIn, sat, lum, 1.f });
        twice = PeriodicApplyPixel(opSmall, twice);
        const auto once = PeriodicApplyPixel(opDouble, { hueIn, sat, lum, 1.f });
        OCIO_CHECK_CLOSE(PeriodicHueCircularDistance(twice[0], once[0]),
                         0.f, kPeriodicSeamTol);
    }
}

OCIO_ADD_TEST(GradingHueCurveOpCPU, periodic_inverse_seam_roundtrip)
{
    // The reverse renderer must undo the forward hue mapping at the seam.  Check
    // HUE_HUE and HUE_FX independently.
    OCIO::GradingBSplineCurveRcPtr hh, hs, hl, ls, ss, ll, sl, hfx;
    PeriodicAddIdentityCurves(hh, hs, hl, ls, ss, ll, sl, hfx);
    hh = OCIO::GradingBSplineCurve::Create(
        { {0.00f, 0.10f}, {0.45f, 0.55f}, {0.90f, 1.00f} }, OCIO::HUE_HUE);
    constexpr float delta = 0.05f;
    hfx = OCIO::GradingBSplineCurve::Create(
        { {0.f, delta}, {0.45f, delta}, {0.9f, delta} }, OCIO::HUE_FX);

    auto gc = std::make_shared<OCIO::GradingHueCurveOpData>(
        OCIO::GRADING_VIDEO, hh, hs, hl, ls, ss, ll, sl, hfx);
    gc->setRGBToHSY(OCIO::HSY_TRANSFORM_NONE);
    OCIO::ConstGradingHueCurveOpDataRcPtr gcc = gc;

    OCIO::ConstOpCPURcPtr fwd;
    OCIO_CHECK_NO_THROW(fwd = OCIO::GetGradingHueCurveCPURenderer(gcc));
    gc->setDirection(OCIO::TRANSFORM_DIR_INVERSE);
    OCIO::ConstOpCPURcPtr rev;
    OCIO_CHECK_NO_THROW(rev = OCIO::GetGradingHueCurveCPURenderer(gcc));

    const float sat = 0.6f;
    const float lum = 0.45f;
    for (float hueIn : { kPeriodicSeamEps, 0.27f, 0.72f, 1.f - kPeriodicSeamEps })
    {
        const std::array<float, 4> in = { hueIn, sat, lum, 1.f };
        const auto mapped = PeriodicApplyPixel(fwd, in);
        const auto recovered = PeriodicApplyPixel(rev, mapped);

        // Hue recovered on the hue wheel; saturation and luma exactly restored.
        OCIO_CHECK_CLOSE(PeriodicHueCircularDistance(recovered[0], hueIn),
                         0.f, kPeriodicSeamTol);
        OCIO_CHECK_CLOSE(recovered[1], sat, kPeriodicPixelTol);
        OCIO_CHECK_CLOSE(recovered[2], lum, kPeriodicPixelTol);
    }
}

OCIO_ADD_TEST(GradingHueCurveOpCPU, periodic_full_hsy_rgb_seam_application)
{
    // End-to-end through the default RGB-to-HSY conversion: hue edits must preserve
    // the periodic meaning at the magenta seam (hue 0) and keep the independent
    // meaning of the curves at the RGB level.
    auto config = OCIO::Config::CreateRaw();

    auto makeTransform = []()
    {
        return OCIO::GradingHueCurveTransform::Create(OCIO::GRADING_VIDEO);
    };
    auto makeProcessor = [&](OCIO::ConstTransformRcPtr t)
    {
        return config->getProcessor(t)->getDefaultCPUProcessor();
    };
    auto applyRgb = [](const OCIO::ConstCPUProcessorRcPtr & p,
                       std::array<float, 3> pixel)
    {
        p->applyRGB(pixel.data());
        return pixel;
    };
    auto luma = [](const std::array<float, 3> & p)
    {
        return 0.2126f * p[0] + 0.7152f * p[1] + 0.0722f * p[2];
    };

    // 1. Gray pixels have an undefined hue: any hue-only edit must leave them
    //    unchanged.
    {
        auto t = makeTransform();
        auto v = t->getValue()->createEditableCopy();
        auto hfx = v->getCurve(OCIO::HUE_FX);
        hfx->setNumControlPoints(2);
        hfx->getControlPoint(0) = OCIO::GradingControlPoint(0.f, 0.1f);
        hfx->getControlPoint(1) = OCIO::GradingControlPoint(0.9f, 0.1f);
        auto hs = v->getCurve(OCIO::HUE_SAT);
        hs->setNumControlPoints(2);
        hs->getControlPoint(0) = OCIO::GradingControlPoint(0.f, 2.f);
        hs->getControlPoint(1) = OCIO::GradingControlPoint(0.9f, 2.f);
        t->setValue(v);
        auto p = makeProcessor(t);

        for (float level : { 0.3f, 0.5f, 0.8f })
        {
            const auto out = applyRgb(p, { level, level, level });
            OCIO_CHECK_CLOSE(out[0], level, kPeriodicRgbTol);
            OCIO_CHECK_CLOSE(out[1], level, kPeriodicRgbTol);
            OCIO_CHECK_CLOSE(out[2], level, kPeriodicRgbTol);
        }
    }

    // 2. Constant HUE_FX rotation: applying it twice equals applying one transform
    //    with twice the delta, and luma is preserved.  Use magenta-ish pixels whose
    //    hues straddle the seam.
    auto makeRotation = [&](float d)
    {
        auto t = makeTransform();
        auto v = t->getValue()->createEditableCopy();
        auto hfx = v->getCurve(OCIO::HUE_FX);
        hfx->setNumControlPoints(3);
        hfx->getControlPoint(0) = OCIO::GradingControlPoint(0.f, d);
        hfx->getControlPoint(1) = OCIO::GradingControlPoint(0.5f, d);
        hfx->getControlPoint(2) = OCIO::GradingControlPoint(0.9f, d);
        t->setValue(v);
        return makeProcessor(t);
    };
    auto rotSmall  = makeRotation(0.08f);
    auto rotDouble = makeRotation(0.16f);

    const std::array<std::array<float, 3>, 3> pixels = { {
        { 0.80f, 0.20f, 0.70f },
        { 0.75f, 0.25f, 0.80f },
        { 0.90f, 0.10f, 0.50f }
    } };
    for (const auto & rgb : pixels)
    {
        auto twice = rgb;
        rotSmall->applyRGB(twice.data());
        rotSmall->applyRGB(twice.data());
        const auto once = applyRgb(rotDouble, rgb);

        for (int c = 0; c < 3; ++c)
        {
            OCIO_CHECK_CLOSE(twice[c], once[c], kPeriodicRgbTol);
        }
        OCIO_CHECK_CLOSE(luma(once), luma(rgb), kPeriodicRgbTol);
    }

    // 3. Seam Lipschitz continuity at the RGB level: two nearby colors near the
    //    magenta seam must stay nearby after a hue remap.  A discontinuity (or a
    //    smooth-but-wrong branch flip) would inflate this ratio.
    {
        auto t = makeTransform();
        auto v = t->getValue()->createEditableCopy();
        auto hh = v->getCurve(OCIO::HUE_HUE);
        hh->setNumControlPoints(3);
        hh->getControlPoint(0) = OCIO::GradingControlPoint(0.00f, 0.10f);
        hh->getControlPoint(1) = OCIO::GradingControlPoint(0.45f, 0.55f);
        hh->getControlPoint(2) = OCIO::GradingControlPoint(0.90f, 1.00f);
        t->setValue(v);
        auto p = makeProcessor(t);

        const std::array<float, 3> c1 = { 0.80f, 0.20f, 0.70f };
        const std::array<float, 3> c2 = { 0.81f, 0.19f, 0.71f };
        const auto o1 = applyRgb(p, c1);
        const auto o2 = applyRgb(p, c2);
        auto dist3 = [](const std::array<float, 3> & a,
                        const std::array<float, 3> & b)
        {
            return std::fabs(a[0] - b[0]) + std::fabs(a[1] - b[1])
                 + std::fabs(a[2] - b[2]);
        };
        const float inDist = dist3(c1, c2);
        const float outDist = dist3(o1, o2);
        OCIO_CHECK_GT(inDist, 0.f);
        OCIO_CHECK_LE(outDist, inDist * 2.f);
        OCIO_CHECK_CLOSE(luma(o1), luma(c1), kPeriodicRgbTol);
    }
}
