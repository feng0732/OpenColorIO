// SPDX-License-Identifier: BSD-3-Clause
// Copyright Contributors to the OpenColorIO Project.


#include <cmath>
#include <sstream>
#include <string>

#include <OpenColorIO/OpenColorIO.h>

#include "testutils/UnitTest.h"

namespace OCIO = OCIO_NAMESPACE;

namespace
{

// Test config exercising the chain from file rules to CPU color processing.
//
// Each input color space has a distinct and easily predictable relationship to the
// scene-linear working space so that the colorimetric result of the chain may be
// checked independently of the position of the rule that was used:
//
//   square_plate  : out = in^2         (ExponentTransform)
//   quad_plate    : out = in^4         (ExponentTransform)
//   offset_plate  : out = in + offset  (MatrixTransform)
//   default_plate : out = in^3         (ExponentTransform, reached via the "default" role)
//   raw           : data space, passthrough
const char CONFIG[] =
    "ocio_profile_version: 2\n"
    "\n"
    "search_path: \"\"\n"
    "strictparsing: false\n"
    "\n"
    "roles:\n"
    "  default: default_plate\n"
    "\n"
    "displays:\n"
    "  sRGB:\n"
    "    - !<View> {name: Linear, colorspace: scene_linear}\n"
    "\n"
    "file_rules:\n"
    "  - !<Rule> {name: LogShots, colorspace: square_plate, pattern: \"*_log_*\", extension: exr}\n"
    "  - !<Rule> {name: ExrShots, colorspace: quad_plate, pattern: \"*\", extension: exr}\n"
    "  - !<Rule> {name: DpxShots, colorspace: offset_plate, pattern: \"*\", extension: dpx}\n"
    "  - !<Rule> {name: RawTextures, colorspace: raw, pattern: \"*\", extension: raw}\n"
    "  - !<Rule> {name: Default, colorspace: default}\n"
    "\n"
    "colorspaces:\n"
    "  - !<ColorSpace>\n"
    "    name: scene_linear\n"
    "\n"
    "  - !<ColorSpace>\n"
    "    name: default_plate\n"
    "    to_scene_reference: !<ExponentTransform> {value: [3, 3, 3, 1]}\n"
    "\n"
    "  - !<ColorSpace>\n"
    "    name: square_plate\n"
    "    to_scene_reference: !<ExponentTransform> {value: [2, 2, 2, 1]}\n"
    "\n"
    "  - !<ColorSpace>\n"
    "    name: quad_plate\n"
    "    to_scene_reference: !<ExponentTransform> {value: [4, 4, 4, 1]}\n"
    "\n"
    "  - !<ColorSpace>\n"
    "    name: offset_plate\n"
    "    to_scene_reference: !<MatrixTransform> {offset: [0.25, 0.5, 0.75, 0]}\n"
    "\n"
    "  - !<ColorSpace>\n"
    "    name: raw\n"
    "    isdata: true\n";

constexpr float kTol = 1e-4f;

// The pixel imported from each test asset. Alpha must always be preserved.
constexpr float kPixel[4] = { 0.5f, 0.25f, 0.75f, 1.f };

OCIO::ConstConfigRcPtr LoadTestConfig()
{
    std::istringstream is(CONFIG);
    return OCIO::Config::CreateFromStream(is);
}

// Outcome of the chain under test.
struct ChainResult
{
    std::string ruleName;   // Name of the file rule that matched the file path.
    std::string colorSpace; // Color space (or role) the rule assigned to the file.
    float rgba[4];          // Pixel after CPU processing into the scene-linear working space.
};

// Run the chain an application uses when importing an asset: the file rules select
// an input color space from the file path, then a CPU processor converts a pixel
// from that color space into the scene-linear working space.
ChainResult RunFileRuleChain(const OCIO::ConstConfigRcPtr & config, const char * filePath)
{
    ChainResult res;

    size_t ruleIndex = 0;
    const char * colorSpace = config->getColorSpaceFromFilepath(filePath, ruleIndex);

    res.ruleName   = config->getFileRules()->getName(ruleIndex);
    res.colorSpace = colorSpace;

    // File rule contract: the color space returned for the file path is the color
    // space stored on the rule that matched.
    OCIO_CHECK_EQUAL(res.colorSpace,
                     std::string(config->getFileRules()->getColorSpace(ruleIndex)));

    OCIO::ConstCPUProcessorRcPtr cpu =
        config->getProcessor(colorSpace, "scene_linear")->getDefaultCPUProcessor();

    res.rgba[0] = kPixel[0];
    res.rgba[1] = kPixel[1];
    res.rgba[2] = kPixel[2];
    res.rgba[3] = kPixel[3];
    cpu->applyRGBA(res.rgba);

    return res;
}

// Independently of the library, compute the expected scene-linear pixel for an input
// pixel coming from each of the config's input color spaces. This encodes the color
// relationship each input color space is expected to have, so the tests verify the
// colorimetric meaning of the selected rule rather than its index in the rule list.
void ComputeExpectedSceneLinear(const std::string & colorSpace, float rgba[4])
{
    auto powAll = [&](float exp)
    {
        rgba[0] = std::pow(rgba[0], exp);
        rgba[1] = std::pow(rgba[1], exp);
        rgba[2] = std::pow(rgba[2], exp);
    };

    if (colorSpace == "square_plate")
    {
        powAll(2.f);
    }
    else if (colorSpace == "quad_plate")
    {
        powAll(4.f);
    }
    else if (colorSpace == "default_plate" || colorSpace == OCIO::ROLE_DEFAULT)
    {
        // The "default" role points to default_plate in this config.
        powAll(3.f);
    }
    else if (colorSpace == "offset_plate")
    {
        rgba[0] += 0.25f;
        rgba[1] += 0.5f;
        rgba[2] += 0.75f;
    }
    else if (colorSpace == "raw" || colorSpace == "scene_linear")
    {
        // Data space, and the working space itself: no conversion.
    }
    else
    {
        throw std::runtime_error("Unexpected color space in test: " + colorSpace);
    }
}

// Check that the chain selected the expected rule, assigned the expected color space,
// and produced the pixel that color space must independently produce.
void CheckChainResult(const ChainResult & res,
                      const char * expectedRule,
                      const char * expectedColorSpace,
                      int line)
{
    OCIO_CHECK_EQUAL_FROM(res.ruleName, std::string(expectedRule), line);
    OCIO_CHECK_EQUAL_FROM(res.colorSpace, std::string(expectedColorSpace), line);

    float expected[4] = { kPixel[0], kPixel[1], kPixel[2], kPixel[3] };
    ComputeExpectedSceneLinear(expectedColorSpace, expected);
    for (int i = 0; i < 4; ++i)
    {
        OCIO_CHECK_CLOSE_FROM(res.rgba[i], expected[i], kTol, line);
    }
}

} // anonymous namespace


OCIO_ADD_TEST(FileRulesProcessor, rule_colorspace_drives_cpu_processing)
{
    // For each file rule, the color space name obtained from the file path and the
    // color transformation applied on the CPU must be consistent with that rule.

    OCIO::ConstConfigRcPtr config;
    OCIO_CHECK_NO_THROW(config = LoadTestConfig());
    OCIO_REQUIRE_ASSERT(config);
    OCIO_CHECK_NO_THROW(config->validate());

    struct TestCase
    {
        const char * filePath;
        const char * ruleName;
        const char * colorSpace;
    };

    const TestCase testCases[] =
    {
        { "/shows/abc/shot010_log_0001.exr", "LogShots",    "square_plate" },
        { "/shows/abc/shot010_0001.exr",     "ExrShots",    "quad_plate"   },
        { "/shows/abc/shot010.0001.dpx",     "DpxShots",    "offset_plate" },
        // Extension matching is case-insensitive when no glob token is used.
        { "/shows/abc/tex/wood.RAW",         "RawTextures", "raw"          },
        // No specific rule matches: the Default rule assigns the "default" role.
        { "/reviews/shot010.mov",            "Default",     "default"      },
    };

    for (const auto & testCase : testCases)
    {
        ChainResult res;
        OCIO_CHECK_NO_THROW(res = RunFileRuleChain(config, testCase.filePath));
        CheckChainResult(res, testCase.ruleName, testCase.colorSpace, __LINE__);
    }

    // Sanity check: the input color spaces used here have genuinely different color
    // relationships, so selecting the wrong rule could not accidentally produce the
    // expected pixel.
    {
        float square[4] = { kPixel[0], kPixel[1], kPixel[2], kPixel[3] };
        float quad[4]   = { kPixel[0], kPixel[1], kPixel[2], kPixel[3] };
        float offset[4] = { kPixel[0], kPixel[1], kPixel[2], kPixel[3] };
        float dflt[4]   = { kPixel[0], kPixel[1], kPixel[2], kPixel[3] };
        ComputeExpectedSceneLinear("square_plate", square);
        ComputeExpectedSceneLinear("quad_plate", quad);
        ComputeExpectedSceneLinear("offset_plate", offset);
        ComputeExpectedSceneLinear("default_plate", dflt);

        OCIO_CHECK_ASSERT(std::fabs(square[0] - quad[0])   > kTol);
        OCIO_CHECK_ASSERT(std::fabs(square[0] - offset[0]) > kTol);
        OCIO_CHECK_ASSERT(std::fabs(square[0] - dflt[0])   > kTol);
        OCIO_CHECK_ASSERT(std::fabs(quad[0]   - offset[0]) > kTol);
        OCIO_CHECK_ASSERT(std::fabs(quad[0]   - dflt[0])   > kTol);
        OCIO_CHECK_ASSERT(std::fabs(offset[0] - dflt[0])   > kTol);
        // None of them is a passthrough.
        OCIO_CHECK_ASSERT(std::fabs(square[0] - kPixel[0]) > kTol);
        OCIO_CHECK_ASSERT(std::fabs(quad[0]   - kPixel[0]) > kTol);
        OCIO_CHECK_ASSERT(std::fabs(offset[0] - kPixel[0]) > kTol);
        OCIO_CHECK_ASSERT(std::fabs(dflt[0]   - kPixel[0]) > kTol);
    }
}

OCIO_ADD_TEST(FileRulesProcessor, overlapping_rules_follow_config_priority)
{
    // A "*_log_*" EXR file matches both the LogShots rule (pattern "*_log_*") and the
    // ExrShots rule (pattern "*"). The rule listed first in the config must win, and
    // the winner must be identifiable by its colorimetric result, not by its index.

    OCIO::ConfigRcPtr config;
    OCIO_CHECK_NO_THROW(config = LoadTestConfig()->createEditableCopy());
    OCIO_REQUIRE_ASSERT(config);

    const char * filePath = "/shows/abc/shot010_log_0001.exr";

    ChainResult res;
    OCIO_CHECK_NO_THROW(res = RunFileRuleChain(config, filePath));
    CheckChainResult(res, "LogShots", "square_plate", __LINE__);

    // Lower the priority of the LogShots rule: the same file must now be imported
    // using the ExrShots rule, i.e. with the quad_plate color relationship.
    auto rules = config->getFileRules()->createEditableCopy();
    OCIO_CHECK_NO_THROW(rules->decreaseRulePriority(rules->getIndexForRule("LogShots")));
    OCIO_CHECK_NO_THROW(config->setFileRules(rules));

    OCIO_CHECK_NO_THROW(res = RunFileRuleChain(config, filePath));
    CheckChainResult(res, "ExrShots", "quad_plate", __LINE__);

    // Raise it back: the original interpretation must be restored.
    rules = config->getFileRules()->createEditableCopy();
    OCIO_CHECK_NO_THROW(rules->increaseRulePriority(rules->getIndexForRule("LogShots")));
    OCIO_CHECK_NO_THROW(config->setFileRules(rules));

    OCIO_CHECK_NO_THROW(res = RunFileRuleChain(config, filePath));
    CheckChainResult(res, "LogShots", "square_plate", __LINE__);
}

OCIO_ADD_TEST(FileRulesProcessor, unmatched_file_uses_default_rule_interpretation)
{
    // A file that matches no specific rule is imported using the Default rule, and
    // the interpretation follows the color space (or role) assigned to that rule.

    OCIO::ConfigRcPtr config;
    OCIO_CHECK_NO_THROW(config = LoadTestConfig()->createEditableCopy());
    OCIO_REQUIRE_ASSERT(config);

    const char * filePath = "/reviews/shot010_final.mov";

    // The Default rule assigns the "default" role, which this config points at
    // default_plate (in^3 relationship). The chain must resolve the role.
    ChainResult res;
    OCIO_CHECK_NO_THROW(res = RunFileRuleChain(config, filePath));
    CheckChainResult(res, "Default", "default", __LINE__);

    // Repointing the Default rule must change the interpretation of unmatched files.
    auto rules = config->getFileRules()->createEditableCopy();
    OCIO_CHECK_NO_THROW(rules->setDefaultRuleColorSpace("offset_plate"));
    OCIO_CHECK_NO_THROW(config->setFileRules(rules));

    OCIO_CHECK_NO_THROW(res = RunFileRuleChain(config, filePath));
    CheckChainResult(res, "Default", "offset_plate", __LINE__);

    // Same when the Default rule points to a data space: passthrough.
    rules = config->getFileRules()->createEditableCopy();
    OCIO_CHECK_NO_THROW(rules->setDefaultRuleColorSpace("raw"));
    OCIO_CHECK_NO_THROW(config->setFileRules(rules));

    OCIO_CHECK_NO_THROW(res = RunFileRuleChain(config, filePath));
    CheckChainResult(res, "Default", "raw", __LINE__);
}

OCIO_ADD_TEST(FileRulesProcessor, path_search_rule_in_chain)
{
    // The ColorSpaceNamePathSearch rule takes its color space from the file path
    // itself; the chain must honor that color space's color relationship.

    OCIO::ConfigRcPtr config;
    OCIO_CHECK_NO_THROW(config = LoadTestConfig()->createEditableCopy());
    OCIO_REQUIRE_ASSERT(config);

    auto rules = config->getFileRules()->createEditableCopy();
    OCIO_CHECK_NO_THROW(rules->insertPathSearchRule(0));
    OCIO_CHECK_NO_THROW(config->setFileRules(rules));

    // The path contains a color space name: it is imported as that color space.
    ChainResult res;
    OCIO_CHECK_NO_THROW(res = RunFileRuleChain(config, "/plates/offset_plate/shot010.0001.exr"));
    CheckChainResult(res, OCIO::FileRules::FilePathSearchRuleName, "offset_plate", __LINE__);

    // The path contains no color space name: the path search rule does not match
    // and the next rules are considered.
    OCIO_CHECK_NO_THROW(res = RunFileRuleChain(config, "/plates/shot010.0001.exr"));
    CheckChainResult(res, "ExrShots", "quad_plate", __LINE__);
}

OCIO_ADD_TEST(FileRulesProcessor, adjusted_rules_survive_save_and_load)
{
    // After adjusting the file rules and saving & reloading the config, the same
    // asset must still be matched by the same rule and interpreted with the same
    // color meaning.

    OCIO::ConfigRcPtr config;
    OCIO_CHECK_NO_THROW(config = LoadTestConfig()->createEditableCopy());
    OCIO_REQUIRE_ASSERT(config);

    // Adjust the rules as a user would from an application:
    //  - insert a new higher-priority rule for client deliveries,
    //  - change the color space assigned by an existing rule,
    //  - reprioritize the remaining rules,
    //  - change the color space of the Default rule.
    auto rules = config->getFileRules()->createEditableCopy();
    OCIO_CHECK_NO_THROW(rules->insertRule(0, "ClientReview", "offset_plate",
                                          "*_client_*", "exr"));
    OCIO_CHECK_NO_THROW(rules->setColorSpace(rules->getIndexForRule("ExrShots"),
                                             "square_plate"));
    OCIO_CHECK_NO_THROW(rules->increaseRulePriority(rules->getIndexForRule("RawTextures")));
    OCIO_CHECK_NO_THROW(rules->setDefaultRuleColorSpace("raw"));
    OCIO_CHECK_NO_THROW(config->setFileRules(rules));

    // Save & reload the config.
    std::stringstream ss;
    OCIO_CHECK_NO_THROW(ss << *config.get());

    OCIO::ConstConfigRcPtr reloaded;
    OCIO_CHECK_NO_THROW(reloaded = OCIO::Config::CreateFromStream(ss));
    OCIO_REQUIRE_ASSERT(reloaded);
    OCIO_CHECK_NO_THROW(reloaded->validate());

    struct TestCase
    {
        const char * filePath;
        const char * ruleName;
        const char * colorSpace;
    };

    const TestCase testCases[] =
    {
        // The new rule wins over the pre-existing EXR rules.
        { "/shows/abc/shot010_client_0001.exr", "ClientReview", "offset_plate" },
        // LogShots keeps its color space and still wins over ExrShots.
        { "/shows/abc/shot010_log_0001.exr",    "LogShots",     "square_plate" },
        // ExrShots now assigns square_plate instead of quad_plate.
        { "/shows/abc/shot010_0001.exr",        "ExrShots",     "square_plate" },
        { "/shows/abc/shot010.0001.dpx",        "DpxShots",     "offset_plate" },
        { "/shows/abc/tex/wood.raw",            "RawTextures",  "raw"          },
        // The Default rule now assigns the raw data space.
        { "/reviews/shot010.mov",               "Default",      "raw"          },
    };

    for (const auto & testCase : testCases)
    {
        ChainResult before, after;
        OCIO_CHECK_NO_THROW(before = RunFileRuleChain(config, testCase.filePath));
        OCIO_CHECK_NO_THROW(after  = RunFileRuleChain(reloaded, testCase.filePath));

        // The selected rule and its color meaning must be identical after the
        // save & load round-trip.
        OCIO_CHECK_EQUAL(after.ruleName, before.ruleName);
        OCIO_CHECK_EQUAL(after.colorSpace, before.colorSpace);
        for (int i = 0; i < 4; ++i)
        {
            OCIO_CHECK_EQUAL(after.rgba[i], before.rgba[i]);
        }

        // And the reloaded chain must still agree with the rule contract and the
        // independent color relationship of each input color space.
        CheckChainResult(after, testCase.ruleName, testCase.colorSpace, __LINE__);
    }

    // Guard against a no-op adjustment: the adjusted config must interpret at least
    // one of these assets differently from the original config.
    OCIO::ConstConfigRcPtr original;
    OCIO_CHECK_NO_THROW(original = LoadTestConfig());

    ChainResult originalRes, adjustedRes;
    OCIO_CHECK_NO_THROW(originalRes = RunFileRuleChain(original, "/shows/abc/shot010_0001.exr"));
    OCIO_CHECK_NO_THROW(adjustedRes = RunFileRuleChain(reloaded, "/shows/abc/shot010_0001.exr"));
    OCIO_CHECK_EQUAL(originalRes.colorSpace, std::string("quad_plate"));
    OCIO_CHECK_EQUAL(adjustedRes.colorSpace, std::string("square_plate"));
    OCIO_CHECK_ASSERT(std::fabs(originalRes.rgba[0] - adjustedRes.rgba[0]) > kTol);
}
