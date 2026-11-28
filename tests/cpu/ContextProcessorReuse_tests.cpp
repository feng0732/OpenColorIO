// SPDX-License-Identifier: BSD-3-Clause
// Copyright Contributors to the OpenColorIO Project.

// Tests for a single (shared) color config used by several "shots", where each
// shot selects its own LUT through context variables.
//
// The LUT files used here are created by the test itself (in a temporary
// directory) so the expectations only depend on the config's resource
// resolution rules and on the numeric content of the LUTs.  Every check looks
// at the resolved resource identity (the file recorded by the Processor) and
// at the resulting pixels, and verifies that processors built for one shot
// keep their color meaning when the context of other shots is changed.


#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <random>
#include <sstream>
#include <stdexcept>
#include <string>

#include <pystring.h>

#include "OpenColorIO/OpenColorIO.h"
#include "testutils/UnitTest.h"
#include "UnitTestUtils.h"

namespace OCIO = OCIO_NAMESPACE;
namespace fs = std::filesystem;


namespace
{

//------------------------------------------------------------------------------
// Self-contained LUT data.  Each shot gets distinct, non-monotonic values so
// that using the wrong resource (or the wrong values) is immediately visible.

constexpr int LutEntryCount = 5;

struct LutData
{
    // values[channel][entry], channel is R, G, B.
    float values[3][LutEntryCount];
};

// sq010/shotA/lut1.clf
const LutData SHOT_A_LUT = { {
    { 0.00f, 0.10f, 0.30f, 0.60f, 1.00f },
    { 0.00f, 0.05f, 0.40f, 0.70f, 0.90f },
    { 0.00f, 0.20f, 0.25f, 0.80f, 0.50f }
} };

// sq010/shotB/lut1.clf
const LutData SHOT_B_LUT = { {
    { 1.00f, 0.80f, 0.60f, 0.30f, 0.10f },
    { 0.90f, 0.60f, 0.30f, 0.20f, 0.05f },
    { 0.50f, 0.40f, 0.30f, 0.20f, 0.10f }
} };

// sq010/common/lut1.clf : used when the shot has no dedicated directory.
const LutData SHOT_FALLBACK_LUT = { {
    { 0.00f, 0.15f, 0.35f, 0.55f, 0.75f },
    { 0.05f, 0.15f, 0.25f, 0.45f, 0.65f },
    { 0.10f, 0.20f, 0.30f, 0.40f, 0.60f }
} };

// sq010/common/lut_alt.clf : selected by changing the LUT_NAME variable.
const LutData SHOT_ALT_LUT = { {
    { 0.20f, 0.40f, 0.60f, 0.80f, 1.00f },
    { 0.10f, 0.30f, 0.50f, 0.70f, 0.90f },
    { 0.50f, 0.60f, 0.70f, 0.80f, 0.90f }
} };

// sq020/common/lut1.clf : selected by changing the SEQ variable.
const LutData SEQ2_LUT = { {
    { 0.05f, 0.25f, 0.45f, 0.65f, 0.85f },
    { 0.30f, 0.20f, 0.10f, 0.40f, 0.50f },
    { 0.90f, 0.70f, 0.50f, 0.30f, 0.10f }
} };


//------------------------------------------------------------------------------
// Evaluate a forward 1D LUT the way OCIO does for 32f pixels: clamp the input
// to the [0, 1] domain and linearly interpolate between the entries.  This is
// the independent definition of the expected result; it does not use OCIO.

float EvaluateLutChannel(const float * lutValues, float value)
{
    const float clamped = std::min(std::max(value, 0.0f), 1.0f);
    const float index   = clamped * float(LutEntryCount - 1);
    const int   low     = int(std::floor(index));
    const int   high    = std::min(low + 1, LutEntryCount - 1);
    const float fraction = index - float(low);

    return lutValues[low] * (1.0f - fraction) + lutValues[high] * fraction;
}


//------------------------------------------------------------------------------
// A temporary directory created for one unit test and removed afterwards.

struct TempDirGuard
{
    explicit TempDirGuard(const std::string & name)
    {
        std::random_device randomDevice;
        std::mt19937_64 engine(randomDevice());
        std::uniform_int_distribution<unsigned long long> distribution;

        for (int attempt = 0; attempt < 16; ++attempt)
        {
            const fs::path candidate = fs::temp_directory_path()
                / ("ocio_context_shot_" + name + "_"
                   + std::to_string(distribution(engine)));

            std::error_code errorCode;
            if (fs::create_directory(candidate, errorCode))
            {
                m_path = candidate;
                return;
            }
        }

        throw std::runtime_error("Could not create a temporary directory for the test.");
    }

    ~TempDirGuard()
    {
        if (!m_path.empty())
        {
            std::error_code errorCode;
            fs::remove_all(m_path, errorCode);
        }
    }

    TempDirGuard(const TempDirGuard &) = delete;
    TempDirGuard & operator=(const TempDirGuard &) = delete;

    std::string get() const { return m_path.string(); }

    fs::path m_path;
};


//------------------------------------------------------------------------------
// Helpers to create the CLF files and the config used by all the shots.

std::string MakeClf(const LutData & lut, int index)
{
    std::ostringstream oss;
    oss << std::setprecision(9);

    oss << "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
           "<ProcessList id=\"b6b2c3d4-0000-4000-8000-00000000000" << index << "\" "
           "compCLFversion=\"3.0\" xmlns=\"http://www.smpte-ra.org/ns/2136-1/2024\">\n"
           "    <LUT1D inBitDepth=\"32f\" outBitDepth=\"32f\">\n"
           "        <Array dim=\"5 3\">\n";

    for (int entry = 0; entry < LutEntryCount; ++entry)
    {
        oss << "            " << lut.values[0][entry]
            << " " << lut.values[1][entry]
            << " " << lut.values[2][entry] << "\n";
    }

    oss << "        </Array>\n"
           "    </LUT1D>\n"
           "</ProcessList>\n";

    return oss.str();
}

void WriteFile(const fs::path & path, const std::string & contents)
{
    std::error_code errorCode;
    fs::create_directories(path.parent_path(), errorCode);
    if (errorCode)
    {
        throw std::runtime_error("Could not create the test directory '"
                                 + path.parent_path().string() + "': " + errorCode.message());
    }

    std::ofstream stream(path, std::ios_base::out | std::ios_base::trunc);
    if (!stream.is_open())
    {
        throw std::runtime_error("Could not create the test file '" + path.string() + "'.");
    }

    stream << contents;
    stream.flush();
    if (stream.fail())
    {
        throw std::runtime_error("Could not write the test file '" + path.string() + "'.");
    }
}

// Directory layout:
//   sq010/shotA/lut1.clf        (shot A selects its own LUT)
//   sq010/shotB/lut1.clf        (shot B selects its own LUT)
//   sq010/common/lut1.clf       (fallback for shots without a directory)
//   sq010/common/lut_alt.clf    (selected with a different LUT_NAME)
//   sq020/common/lut1.clf       (selected with a different SEQ)
void CreateShotLutFiles(const std::string & root)
{
    const fs::path base(root);

    WriteFile(base / "sq010/shotA/lut1.clf",     MakeClf(SHOT_A_LUT, 1));
    WriteFile(base / "sq010/shotB/lut1.clf",     MakeClf(SHOT_B_LUT, 2));
    WriteFile(base / "sq010/common/lut1.clf",    MakeClf(SHOT_FALLBACK_LUT, 3));
    WriteFile(base / "sq010/common/lut_alt.clf", MakeClf(SHOT_ALT_LUT, 4));
    WriteFile(base / "sq020/common/lut1.clf",    MakeClf(SEQ2_LUT, 5));
}

// A single config shared by all the shots.  The LUT is selected using context
// variables in both the search path ($SEQ/$SHOT) and the file name
// ($LUT_NAME).
constexpr char SHARED_CONFIG[] = R"YAML(
ocio_profile_version: 2

environment:
  SEQ: sq010
  SHOT: shotA
  LUT_NAME: lut1.clf

search_path:
  - ./$SEQ/$SHOT
  - ./$SEQ/common

roles:
  default: shot_lut

displays:
  display1:
    - !<View> {name: view1, colorspace: shot_lut}

colorspaces:
  - !<ColorSpace>
    name: reference

  - !<ColorSpace>
    name: shot_lut
    to_reference: !<FileTransform> {src: $LUT_NAME}
)YAML";

OCIO::ConfigRcPtr CreateSharedConfig(const std::string & root)
{
    std::istringstream iss(SHARED_CONFIG);

    OCIO::ConstConfigRcPtr constConfig;
    OCIO_CHECK_NO_THROW(constConfig = OCIO::Config::CreateFromStream(iss));
    OCIO_REQUIRE_ASSERT(constConfig);

    OCIO::ConfigRcPtr config = constConfig->createEditableCopy();
    config->setWorkingDir(root.c_str());
    OCIO_CHECK_NO_THROW(config->validate());

    return config;
}


//------------------------------------------------------------------------------
// The working directory is stored in the config's context so a shot context
// created from it keeps the relative search paths working.

OCIO::ContextRcPtr CreateShotContext(const OCIO::ConstConfigRcPtr & config,
                                     const std::string & shot,
                                     const std::string & lutName,
                                     const std::string & seq)
{
    OCIO::ContextRcPtr context = config->getCurrentContext()->createEditableCopy();
    context->setStringVar("SHOT", shot.c_str());
    context->setStringVar("LUT_NAME", lutName.c_str());
    context->setStringVar("SEQ", seq.c_str());
    return context;
}


//------------------------------------------------------------------------------

std::string ExpectedLutPath(const std::string & root, const std::string & relativePath)
{
    return pystring::os::path::normpath(pystring::os::path::join(root, relativePath));
}

// The Processor records every file it was built from (through the file no-ops
// kept for the metadata).  This is the resource identity check i.e. it does not
// depend on the pixel values.
std::string GetProcessorFile(const OCIO::ConstProcessorRcPtr & processor, unsigned line)
{
    OCIO_REQUIRE_ASSERT_FROM(processor, line);

    OCIO::ConstProcessorMetadataRcPtr metadata = processor->getProcessorMetadata();
    OCIO_REQUIRE_ASSERT_FROM(metadata, line);
    OCIO_REQUIRE_EQUAL_FROM(1, metadata->getNumFiles(), line);

    return std::string(metadata->getFile(0));
}

//------------------------------------------------------------------------------
// Pixels used to compare the color meaning of the processors.  Values outside
// [0, 1] verify the input domain clamping.

struct Pixel
{
    float rgb[3];
};

const Pixel TEST_PIXELS[] =
{
    { { -0.25f, 0.10f, 0.75f } },
    { {  0.00f, 0.33f, 1.00f } },
    { {  0.20f, 0.50f, 1.40f } },
    { {  0.80f, 0.95f, 0.05f } }
};

// Apply the processor and compare each pixel channel with the expected value
// computed directly from the LUT entries.
void CheckPixels(const OCIO::ConstProcessorRcPtr & processor,
                 const LutData & lut,
                 unsigned line)
{
    OCIO_REQUIRE_ASSERT_FROM(processor, line);

    OCIO::ConstCPUProcessorRcPtr cpu;
    OCIO_CHECK_NO_THROW_FROM(cpu = processor->getDefaultCPUProcessor(), line);
    OCIO_REQUIRE_ASSERT_FROM(cpu, line);

    for (const Pixel & expected : TEST_PIXELS)
    {
        float pixel[3]{ expected.rgb[0], expected.rgb[1], expected.rgb[2] };
        OCIO_CHECK_NO_THROW_FROM(cpu->applyRGB(pixel), line);

        for (int channel = 0; channel < 3; ++channel)
        {
            OCIO_CHECK_CLOSE_FROM(pixel[channel],
                                  EvaluateLutChannel(lut.values[channel],
                                                     expected.rgb[channel]),
                                  1e-5f, line);
        }
    }
}

} // anon.


///////////////////////////////////////////////////////////////////////////////
// Context resolution: each shot must resolve the LUT it actually needs.

OCIO_ADD_TEST(ContextProcessorReuse, context_resolution_per_shot)
{
    TempDirGuard directoryGuard("resolution");
    const std::string root = directoryGuard.get();
    CreateShotLutFiles(root);

    OCIO::ConfigRcPtr config = CreateSharedConfig(root);

    // The first search path, i.e. the shot's own directory, wins when the file
    // exists in several search paths.
    OCIO::ContextRcPtr ctxA = CreateShotContext(config, "shotA", "lut1.clf", "sq010");
    OCIO_CHECK_EQUAL_STR(ctxA->resolveStringVar("$SHOT"), "shotA");
    OCIO_CHECK_EQUAL_STR(ctxA->resolveStringVar("${SEQ}/${LUT_NAME}"), "sq010/lut1.clf");
    OCIO_CHECK_EQUAL_STR(ctxA->resolveFileLocation("$LUT_NAME"),
                         ExpectedLutPath(root, "sq010/shotA/lut1.clf"));

    // Same resolution rules for the second shot.
    OCIO::ContextRcPtr ctxB = CreateShotContext(config, "shotB", "lut1.clf", "sq010");
    OCIO_CHECK_EQUAL_STR(ctxB->resolveFileLocation("$LUT_NAME"),
                         ExpectedLutPath(root, "sq010/shotB/lut1.clf"));

    // A shot with no dedicated directory falls back to the next search path.
    OCIO::ContextRcPtr ctxC = CreateShotContext(config, "shotC", "lut1.clf", "sq010");
    OCIO_CHECK_EQUAL_STR(ctxC->resolveFileLocation("$LUT_NAME"),
                         ExpectedLutPath(root, "sq010/common/lut1.clf"));

    // Changing the file name selects another file in the same directories.
    OCIO::ContextRcPtr ctxAlt = CreateShotContext(config, "shotA", "lut_alt.clf", "sq010");
    OCIO_CHECK_EQUAL_STR(ctxAlt->resolveFileLocation("$LUT_NAME"),
                         ExpectedLutPath(root, "sq010/common/lut_alt.clf"));

    // Changing the sequence changes the whole resolved tree.
    OCIO::ContextRcPtr ctxSeq2 = CreateShotContext(config, "shotA", "lut1.clf", "sq020");
    OCIO_CHECK_EQUAL_STR(ctxSeq2->resolveFileLocation("$LUT_NAME"),
                         ExpectedLutPath(root, "sq020/common/lut1.clf"));

    // The context variables actually used to resolve the file are reported.
    {
        OCIO::ContextRcPtr usedVars = OCIO::Context::Create();
        OCIO_CHECK_EQUAL_STR(ctxA->resolveFileLocation("$LUT_NAME", usedVars),
                             ExpectedLutPath(root, "sq010/shotA/lut1.clf"));
        OCIO_CHECK_EQUAL_STR(usedVars->getStringVar("SHOT"), "shotA");
        OCIO_CHECK_EQUAL_STR(usedVars->getStringVar("SEQ"), "sq010");
        OCIO_CHECK_EQUAL_STR(usedVars->getStringVar("LUT_NAME"), "lut1.clf");
    }

    // An unresolvable resource is reported (it must not silently fall back to
    // another shot's LUT).
    OCIO::ContextRcPtr ctxMissing = CreateShotContext(config, "shotZ", "missing.clf", "sq010");
    OCIO_CHECK_THROW_WHAT(ctxMissing->resolveFileLocation("$LUT_NAME"),
                          OCIO::ExceptionMissingFile,
                          "could not be located");

    // The config's own context is independent from the shot contexts: it still
    // resolves the default values from the config file.
    OCIO_CHECK_EQUAL_STR(config->getCurrentContext()->resolveFileLocation("$LUT_NAME"),
                         ExpectedLutPath(root, "sq010/shotA/lut1.clf"));

    // Changing the variables of a context changes its resolution, without
    // affecting the other contexts or the config's current context.
    ctxA->setStringVar("SHOT", "shotB");
    OCIO_CHECK_EQUAL_STR(ctxA->resolveFileLocation("$LUT_NAME"),
                         ExpectedLutPath(root, "sq010/shotB/lut1.clf"));
    OCIO_CHECK_EQUAL_STR(ctxB->resolveFileLocation("$LUT_NAME"),
                         ExpectedLutPath(root, "sq010/shotB/lut1.clf"));
    OCIO_CHECK_EQUAL_STR(config->getCurrentContext()->resolveFileLocation("$LUT_NAME"),
                         ExpectedLutPath(root, "sq010/shotA/lut1.clf"));
}


///////////////////////////////////////////////////////////////////////////////
// Processors built for each shot must use the resource resolved for that shot,
// both in their identity and in their pixel results.

OCIO_ADD_TEST(ContextProcessorReuse, per_shot_processor_identity_and_pixels)
{
    TempDirGuard directoryGuard("processors");
    const std::string root = directoryGuard.get();
    CreateShotLutFiles(root);

    OCIO::ConfigRcPtr config = CreateSharedConfig(root);

    OCIO::ContextRcPtr ctxA = CreateShotContext(config, "shotA", "lut1.clf", "sq010");
    OCIO::ContextRcPtr ctxB = CreateShotContext(config, "shotB", "lut1.clf", "sq010");
    OCIO::ContextRcPtr ctxC = CreateShotContext(config, "shotC", "lut1.clf", "sq010");

    OCIO::ConstProcessorRcPtr procA, procB, procC;
    OCIO_CHECK_NO_THROW(procA = config->getProcessor(ctxA, "shot_lut", "reference"));
    OCIO_CHECK_NO_THROW(procB = config->getProcessor(ctxB, "shot_lut", "reference"));
    OCIO_CHECK_NO_THROW(procC = config->getProcessor(ctxC, "shot_lut", "reference"));
    OCIO_REQUIRE_ASSERT(procA);
    OCIO_REQUIRE_ASSERT(procB);
    OCIO_REQUIRE_ASSERT(procC);

    // Sanity check of the test data: using the wrong LUT must be detectable.
    OCIO_CHECK_GT(std::abs(EvaluateLutChannel(SHOT_A_LUT.values[0], 0.33f)
                           - EvaluateLutChannel(SHOT_B_LUT.values[0], 0.33f)), 0.01f);
    OCIO_CHECK_GT(std::abs(EvaluateLutChannel(SHOT_A_LUT.values[0], 0.33f)
                           - EvaluateLutChannel(SHOT_FALLBACK_LUT.values[0], 0.33f)), 0.01f);

    // Resource identity: each processor records the LUT of its own shot.
    OCIO_CHECK_EQUAL_STR(GetProcessorFile(procA, __LINE__),
                         ExpectedLutPath(root, "sq010/shotA/lut1.clf"));
    OCIO_CHECK_EQUAL_STR(GetProcessorFile(procB, __LINE__),
                         ExpectedLutPath(root, "sq010/shotB/lut1.clf"));
    OCIO_CHECK_EQUAL_STR(GetProcessorFile(procC, __LINE__),
                         ExpectedLutPath(root, "sq010/common/lut1.clf"));

    // Distinct resources lead to distinct processors and cache IDs.
    OCIO_CHECK_NE(procA, procB);
    OCIO_CHECK_NE(procA, procC);
    OCIO_CHECK_NE(procB, procC);
    OCIO_CHECK_NE(std::string(procA->getCacheID()), std::string(procB->getCacheID()));
    OCIO_CHECK_NE(std::string(procA->getCacheID()), std::string(procC->getCacheID()));

    // Pixel results correspond to the LUT of the resolved resource.
    CheckPixels(procA, SHOT_A_LUT, __LINE__);
    CheckPixels(procB, SHOT_B_LUT, __LINE__);
    CheckPixels(procC, SHOT_FALLBACK_LUT, __LINE__);

    // Processor reuse: another context instance with the same values (plus an
    // unused context variable) gets the very same cached processor.
    OCIO::ContextRcPtr ctxA2 = CreateShotContext(config, "shotA", "lut1.clf", "sq010");
    ctxA2->setStringVar("UNUSED_VAR", "some unrelated value");
    OCIO::ConstProcessorRcPtr procA2;
    OCIO_CHECK_NO_THROW(procA2 = config->getProcessor(ctxA2, "shot_lut", "reference"));
    OCIO_CHECK_EQUAL(procA, procA2);

    // ... including its CPU processor.
    OCIO::ConstCPUProcessorRcPtr cpuA, cpuA2;
    OCIO_CHECK_NO_THROW(cpuA  = procA->getDefaultCPUProcessor());
    OCIO_CHECK_NO_THROW(cpuA2 = procA2->getDefaultCPUProcessor());
    OCIO_CHECK_EQUAL(cpuA, cpuA2);

    // Reusing a processor does not change its color meaning.
    CheckPixels(procA2, SHOT_A_LUT, __LINE__);

    // Changing a context variable that is used by the resolution gives a
    // different processor.
    OCIO::ContextRcPtr ctxB2 = CreateShotContext(config, "shotB", "lut1.clf", "sq010");
    OCIO::ConstProcessorRcPtr procB2;
    OCIO_CHECK_NO_THROW(procB2 = config->getProcessor(ctxB2, "shot_lut", "reference"));
    OCIO_CHECK_NE(procA, procB2);
    OCIO_CHECK_EQUAL_STR(GetProcessorFile(procB2, __LINE__),
                         ExpectedLutPath(root, "sq010/shotB/lut1.clf"));
    CheckPixels(procB2, SHOT_B_LUT, __LINE__);
}


///////////////////////////////////////////////////////////////////////////////
// Switching the shot (or changing the context) must not change the color
// meaning of the processors already built for the other shots.

OCIO_ADD_TEST(ContextProcessorReuse, retained_processors_keep_color_meaning)
{
    TempDirGuard directoryGuard("retained");
    const std::string root = directoryGuard.get();
    CreateShotLutFiles(root);

    OCIO::ConfigRcPtr config = CreateSharedConfig(root);

    const std::string fileA = ExpectedLutPath(root, "sq010/shotA/lut1.clf");
    const std::string fileB = ExpectedLutPath(root, "sq010/shotB/lut1.clf");
    const std::string fileAlt = ExpectedLutPath(root, "sq010/common/lut_alt.clf");

    // Build (and keep) the processors for two shots.
    OCIO::ContextRcPtr ctxA = CreateShotContext(config, "shotA", "lut1.clf", "sq010");
    OCIO::ContextRcPtr ctxB = CreateShotContext(config, "shotB", "lut1.clf", "sq010");

    OCIO::ConstProcessorRcPtr procA, procB;
    OCIO_CHECK_NO_THROW(procA = config->getProcessor(ctxA, "shot_lut", "reference"));
    OCIO_CHECK_NO_THROW(procB = config->getProcessor(ctxB, "shot_lut", "reference"));
    OCIO_REQUIRE_ASSERT(procA);
    OCIO_REQUIRE_ASSERT(procB);

    const std::string cacheIDA = procA->getCacheID();
    const std::string cacheIDB = procB->getCacheID();
    OCIO_CHECK_NE(cacheIDA, cacheIDB);

    CheckPixels(procA, SHOT_A_LUT, __LINE__);
    CheckPixels(procB, SHOT_B_LUT, __LINE__);

    // Switch the shared config to another shot, selecting another LUT, and
    // build the processor for that shot.
    OCIO_CHECK_NO_THROW(config->addEnvironmentVar("SHOT", "shotC"));
    OCIO_CHECK_NO_THROW(config->addEnvironmentVar("LUT_NAME", "lut_alt.clf"));
    OCIO_CHECK_EQUAL_STR(config->getCurrentContext()->resolveFileLocation("$LUT_NAME"), fileAlt);

    OCIO::ConstProcessorRcPtr procC;
    OCIO_CHECK_NO_THROW(procC = config->getProcessor("shot_lut", "reference"));
    OCIO_REQUIRE_ASSERT(procC);
    OCIO_CHECK_EQUAL_STR(GetProcessorFile(procC, __LINE__), fileAlt);
    CheckPixels(procC, SHOT_ALT_LUT, __LINE__);

    // The processors already built keep their own resource and color meaning.
    OCIO_CHECK_EQUAL_STR(GetProcessorFile(procA, __LINE__), fileA);
    OCIO_CHECK_EQUAL_STR(GetProcessorFile(procB, __LINE__), fileB);
    OCIO_CHECK_EQUAL_STR(procA->getCacheID(), cacheIDA);
    OCIO_CHECK_EQUAL_STR(procB->getCacheID(), cacheIDB);
    CheckPixels(procA, SHOT_A_LUT, __LINE__);
    CheckPixels(procB, SHOT_B_LUT, __LINE__);

    // Changing a context object that was used to build a processor only
    // affects the next resolutions: the retained processor still uses the LUT
    // it was built from.
    ctxA->setStringVar("SHOT", "shotB");
    OCIO_CHECK_EQUAL_STR(ctxA->resolveFileLocation("$LUT_NAME"), fileB);
    OCIO_CHECK_EQUAL_STR(GetProcessorFile(procA, __LINE__), fileA);
    CheckPixels(procA, SHOT_A_LUT, __LINE__);

    // Clearing the config processor cache and all the global caches does not
    // change the color meaning of the retained processors.
    config->clearProcessorCache();
    OCIO::ClearAllCaches();
    OCIO_CHECK_EQUAL_STR(GetProcessorFile(procA, __LINE__), fileA);
    CheckPixels(procA, SHOT_A_LUT, __LINE__);
    CheckPixels(procB, SHOT_B_LUT, __LINE__);

    // Going back to the original shot rebuilds the same color transformation
    // (same cache ID) even though it is a new processor instance.
    OCIO_CHECK_NO_THROW(config->addEnvironmentVar("SHOT", "shotA"));
    OCIO_CHECK_NO_THROW(config->addEnvironmentVar("LUT_NAME", "lut1.clf"));

    OCIO::ConstProcessorRcPtr procABack;
    OCIO_CHECK_NO_THROW(procABack = config->getProcessor("shot_lut", "reference"));
    OCIO_REQUIRE_ASSERT(procABack);
    OCIO_CHECK_EQUAL_STR(GetProcessorFile(procABack, __LINE__), fileA);
    OCIO_CHECK_EQUAL_STR(procABack->getCacheID(), cacheIDA);
    OCIO_CHECK_NE(procABack, procA);
    CheckPixels(procABack, SHOT_A_LUT, __LINE__);

    // A resource that cannot be resolved raises an error and does not disturb
    // the processors that were already built.
    OCIO_CHECK_NO_THROW(config->addEnvironmentVar("LUT_NAME", "missing.clf"));
    OCIO_CHECK_THROW_WHAT(config->getProcessor("shot_lut", "reference"),
                          OCIO::Exception,
                          "could not be located");
    OCIO_CHECK_EQUAL_STR(GetProcessorFile(procA, __LINE__), fileA);
    CheckPixels(procA, SHOT_A_LUT, __LINE__);
    CheckPixels(procB, SHOT_B_LUT, __LINE__);
}
