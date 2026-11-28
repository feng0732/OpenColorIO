// SPDX-License-Identifier: BSD-3-Clause
// Copyright Contributors to the OpenColorIO Project.


#include <array>
#include <cmath>
#include <stdexcept>
#include <sstream>
#include <string>
#include <vector>

#include "ops/cdl/CDLOpData.h"
#include "ops/fixedfunction/FixedFunctionOpData.h"
#include "ops/gamma/GammaOpData.h"
#include "ops/log/LogOpData.h"

#include "transforms/LookTransform.cpp"

#include "testutils/UnitTest.h"
#include "UnitTestUtils.h"

namespace OCIO = OCIO_NAMESPACE;


OCIO_ADD_TEST(LookTransform, basic)
{
    OCIO::LookTransformRcPtr look = OCIO::LookTransform::Create();
    OCIO_CHECK_EQUAL(look->getDirection(), OCIO::TRANSFORM_DIR_FORWARD);

    look->setDirection(OCIO::TRANSFORM_DIR_INVERSE);
    OCIO_CHECK_EQUAL(look->getDirection(), OCIO::TRANSFORM_DIR_INVERSE);

    OCIO_CHECK_EQUAL(look->getSrc(), std::string(""));
    OCIO_CHECK_EQUAL(look->getDst(), std::string(""));
    OCIO_CHECK_EQUAL(look->getLooks(), std::string(""));

    OCIO_CHECK_THROW_WHAT(look->validate(), OCIO::Exception, "empty source");

    const std::string src{ "src" };
    const std::string dst{ "dst" };
    const std::string looks{ "look1, look2, look3" };

    look->setSrc(src.c_str());
    OCIO_CHECK_EQUAL(look->getSrc(), src);

    OCIO_CHECK_THROW_WHAT(look->validate(), OCIO::Exception, "empty destination");

    look->setDst(dst.c_str());
    OCIO_CHECK_EQUAL(look->getDst(), dst);

    OCIO_CHECK_NO_THROW(look->validate());

    look->setLooks(looks.c_str());
    OCIO_CHECK_EQUAL(look->getLooks(), looks);

    OCIO_CHECK_ASSERT(!look->getSkipColorSpaceConversion());
    look->setSkipColorSpaceConversion(true);
    OCIO_CHECK_ASSERT(look->getSkipColorSpaceConversion());

    // Copy and check copy has same values.
    auto tr = look->createEditableCopy();
    look = OCIO_DYNAMIC_POINTER_CAST<OCIO::LookTransform>(tr);
    OCIO_CHECK_EQUAL(look->getSrc(), src);
    OCIO_CHECK_EQUAL(look->getDst(), dst);
    OCIO_CHECK_EQUAL(look->getLooks(), looks);
    OCIO_CHECK_ASSERT(look->getSkipColorSpaceConversion());

    // Using null is similar as using an empty string.
    look->setSrc(nullptr);
    OCIO_CHECK_EQUAL(look->getSrc(), std::string(""));

    look->setDst(nullptr);
    OCIO_CHECK_EQUAL(look->getDst(), std::string(""));
}

namespace
{
void ValidateTransform(OCIO::ConstOpRcPtr & op, const std::string & name,
                       OCIO::TransformDirection dir, unsigned line)
{
    OCIO_REQUIRE_EQUAL_FROM(op->data()->getFormatMetadata().getNumAttributes(), 1, line);
    OCIO_CHECK_EQUAL_FROM(op->data()->getFormatMetadata().getAttributeValue(0), name, line);

    auto ff = OCIO_DYNAMIC_POINTER_CAST<const OCIO::FixedFunctionOpData>(op->data());
    OCIO_REQUIRE_ASSERT_FROM(ff, line);
    OCIO_CHECK_EQUAL_FROM(ff->getDirection(), dir, line);
}
}

OCIO_ADD_TEST(LookTransform, build_look_ops)
{
    constexpr const char * OCIO_CONFIG{ R"(
ocio_profile_version: 2

roles:
  default: raw

displays:
  sRGB:
    - !<View> {name: Raw, colorspace: raw}

looks:
  - !<Look>
    name: look1
    process_space: look1_cs
    transform: !<FixedFunctionTransform> {name: look1 trans, style: ACES_RedMod03}

  - !<Look>
    name: look2
    process_space: look2_3_cs
    transform: !<FixedFunctionTransform> {name: look2 trans, style: ACES_RedMod03}
    inverse_transform: !<FixedFunctionTransform> {name: look2 inverse trans, style: ACES_RedMod03}

  - !<Look>
    name: look3
    process_space: look2_3_cs
    inverse_transform: !<FixedFunctionTransform> {name: look3 inverse trans, style: ACES_RedMod03}

colorspaces:
  - !<ColorSpace>
    name: raw
    family: raw
    bitdepth: 32f
    description: |
      A raw color space. Conversions to and from this space are no-ops.
    isdata: true

  - !<ColorSpace>
    name: source
    to_scene_reference: !<FixedFunctionTransform> {name: src, style: ACES_RedMod03}

  - !<ColorSpace>
    name: destination
    from_scene_reference: !<FixedFunctionTransform> {name: dst, style: ACES_RedMod03}

  - !<ColorSpace>
    name: look1_cs
    to_scene_reference: !<FixedFunctionTransform> {name: look1_cs trans, style: ACES_RedMod03}

  - !<ColorSpace>
    name: look2_3_cs
    to_scene_reference: !<FixedFunctionTransform> {name: look2_3_cs trans, style: ACES_RedMod03}
)" };

    std::istringstream is;
    is.str(OCIO_CONFIG);

    OCIO::ConstConfigRcPtr config;
    OCIO_CHECK_NO_THROW(config = OCIO::Config::CreateFromStream(is));
    OCIO_CHECK_NO_THROW(config->validate());

    // Create look transform with source and destination color spaces, and 3 looks. Each look
    // has its own process space.
    OCIO::LookTransformRcPtr lt = OCIO::LookTransform::Create();
    lt->setSrc("source");
    lt->setDst("destination");
    lt->setLooks("look1, +look2, -look3");

    // Create ops in forward direction.
    OCIO::OpRcPtrVec ops;
    OCIO_CHECK_NO_THROW(OCIO::BuildLookOps(ops, *config, config->getCurrentContext(),
                                           *lt, OCIO::TRANSFORM_DIR_FORWARD));
    OCIO_CHECK_NO_THROW(ops.validate());
    OCIO_REQUIRE_EQUAL(ops.size(), 18); // There are many no-ops.

    // Source color space to look1 process color space.
    // No-ops are created at the beginning and at the end of the color space conversion.
    OCIO::ConstOpRcPtr op = ops[0];
    OCIO_CHECK_ASSERT(op->isNoOpType());
    op = ops[1]; // Source to ref.
    ValidateTransform(op, "src", OCIO::TRANSFORM_DIR_FORWARD, __LINE__);
    op = ops[2]; // Ref to look1_cs.
    ValidateTransform(op, "look1_cs trans", OCIO::TRANSFORM_DIR_INVERSE, __LINE__);
    op = ops[3];
    OCIO_CHECK_ASSERT(op->isNoOpType());

    // Look1 transform.
    op = ops[4]; // No-op added before each look.
    OCIO_CHECK_ASSERT(op->isNoOpType());
    op = ops[5];
    ValidateTransform(op, "look1 trans", OCIO::TRANSFORM_DIR_FORWARD, __LINE__);

    // Look1 process color space to look2 process color space.
    op = ops[6];
    OCIO_CHECK_ASSERT(op->isNoOpType());
    op = ops[7]; // Look1 cs to ref.
    ValidateTransform(op, "look1_cs trans", OCIO::TRANSFORM_DIR_FORWARD, __LINE__);
    op = ops[8]; // Ref to look2_3_cs.
    ValidateTransform(op, "look2_3_cs trans", OCIO::TRANSFORM_DIR_INVERSE, __LINE__);
    op = ops[9];
    OCIO_CHECK_ASSERT(op->isNoOpType());

    // Look2 transform.
    op = ops[10];
    OCIO_CHECK_ASSERT(op->isNoOpType());
    // Look2 has both forward and inverse, using forward.
    op = ops[11];
    ValidateTransform(op, "look2 trans", OCIO::TRANSFORM_DIR_FORWARD, __LINE__);

    // No color space conversion: look2 & look3 have the same process color space.

    // Look3 transform.
    op = ops[12];
    OCIO_CHECK_ASSERT(op->isNoOpType());
    // Look3 is applied with a "-" so want to use the inverse_transform direction.
    op = ops[13];
    ValidateTransform(op, "look3 inverse trans", OCIO::TRANSFORM_DIR_FORWARD, __LINE__);

    // Look3 process color space to destination color space.
    op = ops[14];
    OCIO_CHECK_ASSERT(op->isNoOpType());
    op = ops[15]; // Look2_3_cs to ref.
    ValidateTransform(op, "look2_3_cs trans", OCIO::TRANSFORM_DIR_FORWARD, __LINE__);
    op = ops[16]; // Ref to detination.
    ValidateTransform(op, "dst", OCIO::TRANSFORM_DIR_FORWARD, __LINE__);
    op = ops[17];
    OCIO_CHECK_ASSERT(op->isNoOpType());

    // Test in inverse direction.
    ops.clear();
    OCIO_CHECK_NO_THROW(OCIO::BuildLookOps(ops, *config, config->getCurrentContext(),
                                           *lt, OCIO::TRANSFORM_DIR_INVERSE));
    OCIO_CHECK_NO_THROW(ops.validate());
    OCIO_REQUIRE_EQUAL(ops.size(), 18);

    // Destination color space to Look3 process color space.
    op = ops[0];
    OCIO_CHECK_ASSERT(op->isNoOpType());
    op = ops[1];
    ValidateTransform(op, "dst", OCIO::TRANSFORM_DIR_INVERSE, __LINE__);
    op = ops[2];
    ValidateTransform(op, "look2_3_cs trans", OCIO::TRANSFORM_DIR_INVERSE, __LINE__);
    op = ops[3];
    OCIO_CHECK_ASSERT(op->isNoOpType());

    // Look3 transform.
    op = ops[4];
    OCIO_CHECK_ASSERT(op->isNoOpType());
    op = ops[5];
    // Forward transform is not available, so use the inverse of the inverse_transform.
    ValidateTransform(op, "look3 inverse trans", OCIO::TRANSFORM_DIR_INVERSE, __LINE__);

    // No color space conversion: look3 and look2 have the same process color space.

    // Look2 transform.
    op = ops[6];
    OCIO_CHECK_ASSERT(op->isNoOpType());
    // Look2 has both forward and inverse, using inverse.
    op = ops[7];
    ValidateTransform(op, "look2 inverse trans", OCIO::TRANSFORM_DIR_FORWARD, __LINE__);

    // Look2 process color space to look1 process color space.
    op = ops[8];
    OCIO_CHECK_ASSERT(op->isNoOpType());
    op = ops[9];
    ValidateTransform(op, "look2_3_cs trans", OCIO::TRANSFORM_DIR_FORWARD, __LINE__);
    op = ops[10];
    ValidateTransform(op, "look1_cs trans", OCIO::TRANSFORM_DIR_INVERSE, __LINE__);
    op = ops[11];
    OCIO_CHECK_ASSERT(op->isNoOpType());

    // Look1 transform.
    op = ops[12];
    OCIO_CHECK_ASSERT(op->isNoOpType());
    op = ops[13];
    // Inverse_transform not available so use the inverse of the forward transform.
    ValidateTransform(op, "look1 trans", OCIO::TRANSFORM_DIR_INVERSE, __LINE__);

    // Look1 process color space to source color space.
    op = ops[14];
    OCIO_CHECK_ASSERT(op->isNoOpType());
    op = ops[15];
    ValidateTransform(op, "look1_cs trans", OCIO::TRANSFORM_DIR_FORWARD, __LINE__);
    op = ops[16];
    ValidateTransform(op, "src", OCIO::TRANSFORM_DIR_INVERSE, __LINE__);
    op = ops[17];
    OCIO_CHECK_ASSERT(op->isNoOpType());
}

OCIO_ADD_TEST(LookTransform, build_look_options_ops)
{
    constexpr const char * OCIO_CONFIG{ R"(
ocio_profile_version: 2

search_path: luts

roles:
  default: raw

displays:
  sRGB:
    - !<View> {name: Raw, colorspace: raw}

looks:
  - !<Look>
    name: look1
    process_space: raw
    transform: !<FileTransform> {src: missingfile}

  - !<Look>
    name: look2
    process_space: look2_cs
    transform: !<FixedFunctionTransform> {name: look2 trans, style: ACES_RedMod03}

  - !<Look>
    name: look3
    process_space: look3_cs
    transform: !<FixedFunctionTransform> {name: look3 trans, style: ACES_RedMod03}

  - !<Look>
    name: look4
    process_space: look4_cs
    transform: !<FixedFunctionTransform> {name: look4 trans, style: ACES_RedMod03}

  - !<Look>
    name: look5
    process_space: raw
    transform: !<FileTransform> {src: missingfile}

colorspaces:
  - !<ColorSpace>
    name: raw
    family: raw
    bitdepth: 32f
    description: |
      A raw color space. Conversions to and from this space are no-ops.
    isdata: true

  - !<ColorSpace>
    name: source
    to_scene_reference: !<FixedFunctionTransform> {name: src, style: ACES_RedMod03}

  - !<ColorSpace>
    name: destination
    from_scene_reference: !<FixedFunctionTransform> {name: dst, style: ACES_RedMod03}

  - !<ColorSpace>
    name: look2_cs
    to_scene_reference: !<FixedFunctionTransform> {name: look2_cs trans, style: ACES_RedMod03}

  - !<ColorSpace>
    name: look3_cs
    to_scene_reference: !<FixedFunctionTransform> {name: look3_cs trans, style: ACES_RedMod03}

  - !<ColorSpace>
    name: look4_cs
    to_scene_reference: !<FixedFunctionTransform> {name: look4_cs trans, style: ACES_RedMod03}
)" };

    std::istringstream is;
    is.str(OCIO_CONFIG);

    OCIO::ConstConfigRcPtr config;
    OCIO_CHECK_NO_THROW(config = OCIO::Config::CreateFromStream(is));
    OCIO_CHECK_NO_THROW(config->validate());

    // LookTransform options test.  First option (1) gets missing file error,
    // second option (2 & 3) works, third option (3 & 4) not needed.

    OCIO::LookTransformRcPtr lt = OCIO::LookTransform::Create();
    const std::string src{ "source" };
    lt->setSrc(src.c_str());
    const std::string dst{ "destination" };
    lt->setDst(dst.c_str());
    lt->setLooks("look1 | look2, look3 | look3, look4");

    // First option fails with a missing file, second option is fine: look2, look3.
    OCIO::OpRcPtrVec ops;
    OCIO_CHECK_NO_THROW(OCIO::BuildLookOps(ops, *config, config->getCurrentContext(),
                                           *lt, OCIO::TRANSFORM_DIR_FORWARD));
    OCIO_CHECK_NO_THROW(ops.validate());
    OCIO_REQUIRE_EQUAL(ops.size(), 16);
    OCIO::ConstOpRcPtr op = ops[0];
    OCIO_CHECK_ASSERT(op->isNoOpType());
    op = ops[1]; // Src to ref.
    ValidateTransform(op, "src", OCIO::TRANSFORM_DIR_FORWARD, __LINE__);
    op = ops[2]; // Ref to look2_cs.
    ValidateTransform(op, "look2_cs trans", OCIO::TRANSFORM_DIR_INVERSE, __LINE__);
    op = ops[3];
    OCIO_CHECK_ASSERT(op->isNoOpType());
    op = ops[4];
    OCIO_CHECK_ASSERT(op->isNoOpType());
    op = ops[5]; // Look2 transform.
    ValidateTransform(op, "look2 trans", OCIO::TRANSFORM_DIR_FORWARD, __LINE__);
    op = ops[6];
    OCIO_CHECK_ASSERT(op->isNoOpType());
    op = ops[7]; // Look2_cs to ref.
    ValidateTransform(op, "look2_cs trans", OCIO::TRANSFORM_DIR_FORWARD, __LINE__);
    op = ops[8]; // Ref to look3_cs.
    ValidateTransform(op, "look3_cs trans", OCIO::TRANSFORM_DIR_INVERSE, __LINE__);
    op = ops[9];
    OCIO_CHECK_ASSERT(op->isNoOpType());
    op = ops[10];
    OCIO_CHECK_ASSERT(op->isNoOpType());
    op = ops[11]; // Look3 transform.
    ValidateTransform(op, "look3 trans", OCIO::TRANSFORM_DIR_FORWARD, __LINE__);
    op = ops[12];
    OCIO_CHECK_ASSERT(op->isNoOpType());
    op = ops[13]; // Look3_cs to ref.
    ValidateTransform(op, "look3_cs trans", OCIO::TRANSFORM_DIR_FORWARD, __LINE__);
    op = ops[14]; // Ref to dst.
    ValidateTransform(op, "dst", OCIO::TRANSFORM_DIR_FORWARD, __LINE__);
    op = ops[15];
    OCIO_CHECK_ASSERT(op->isNoOpType());

    // Test in inverse direction.
    // Options are tried in the same order (3rd option is not tried before second one).
    // Looks of the second option are reversed: look3, look2.
    ops.clear();
    OCIO_CHECK_NO_THROW(OCIO::BuildLookOps(ops, *config, config->getCurrentContext(),
                                           *lt, OCIO::TRANSFORM_DIR_INVERSE));
    OCIO_CHECK_NO_THROW(ops.validate());
    OCIO_REQUIRE_EQUAL(ops.size(), 16);
    op = ops[0];
    OCIO_CHECK_ASSERT(op->isNoOpType());
    op = ops[1];
    ValidateTransform(op, "dst", OCIO::TRANSFORM_DIR_INVERSE, __LINE__);
    op = ops[2];
    ValidateTransform(op, "look3_cs trans", OCIO::TRANSFORM_DIR_INVERSE, __LINE__);
    op = ops[3];
    OCIO_CHECK_ASSERT(op->isNoOpType());
    op = ops[4];
    OCIO_CHECK_ASSERT(op->isNoOpType());
    op = ops[5];
    ValidateTransform(op, "look3 trans", OCIO::TRANSFORM_DIR_INVERSE, __LINE__);
    op = ops[6];
    OCIO_CHECK_ASSERT(op->isNoOpType());
    op = ops[7];
    ValidateTransform(op, "look3_cs trans", OCIO::TRANSFORM_DIR_FORWARD, __LINE__);
    op = ops[8];
    ValidateTransform(op, "look2_cs trans", OCIO::TRANSFORM_DIR_INVERSE, __LINE__);
    op = ops[9];
    OCIO_CHECK_ASSERT(op->isNoOpType());
    op = ops[10];
    OCIO_CHECK_ASSERT(op->isNoOpType());
    op = ops[11];
    ValidateTransform(op, "look2 trans", OCIO::TRANSFORM_DIR_INVERSE, __LINE__);
    op = ops[12];
    OCIO_CHECK_ASSERT(op->isNoOpType());
    op = ops[13];
    ValidateTransform(op, "look2_cs trans", OCIO::TRANSFORM_DIR_FORWARD, __LINE__);
    op = ops[14];
    ValidateTransform(op, "src", OCIO::TRANSFORM_DIR_INVERSE, __LINE__);
    op = ops[15];
    OCIO_CHECK_ASSERT(op->isNoOpType());

    // Replace look3 by look5 so that look options will fail, an exception will be thrown.
    // Looks has three options, first one involves look1 and the other two involve look5.

    lt->setLooks("look1 | look2, look5 | look5, look4");

    OCIO_CHECK_THROW_WHAT(OCIO::BuildLookOps(ops, *config, config->getCurrentContext(),
                                             *lt, OCIO::TRANSFORM_DIR_FORWARD),
                          OCIO::Exception,
                          "The specified file reference 'missingfile' could not be located");

}

OCIO_ADD_TEST(LookTransform, context_variables)
{
    constexpr const char * OCIO_CONFIG{ R"(
ocio_profile_version: 2

environment: { FILE1: cdl_test1.cc, FILE2: cdl_test1.cc }

roles:
  default: cs1

file_rules:
  - !<Rule> {name: Default, colorspace: default}

displays:
  Disp1:
  - !<View> {name: View1, colorspace: cs1}

looks:
  - !<Look>
    name: look1
    process_space: default
    transform: !<FileTransform> {src: $FILE1}
  - !<Look>
    name: look2
    process_space: default
    inverse_transform: !<LookTransform> {src: default, dst: cs2, looks: +look1}
  - !<Look>
    name: look3
    process_space: default
    transform: !<CDLTransform> {offset: [0.1, 0.1, 0.1]}
  - !<Look>
    name: look4
    process_space: cs4
    transform: !<CDLTransform> {offset: [0.1, 0.1, 0.1]}

colorspaces:
  - !<ColorSpace>
    name: cs1
  - !<ColorSpace>
    name: cs2
    from_reference: !<MatrixTransform> {offset: [0.11, 0.12, 0.13, 0]}
  - !<ColorSpace>
    name: cs3
    from_reference: !<MatrixTransform> {offset: [0.1, 0.2, 0.3, 0]}
  - !<ColorSpace>
    name: cs4
    from_reference: !<FileTransform> {src: $FILE2}
)" };

    std::istringstream is;
    is.str(OCIO_CONFIG);

    OCIO::ContextRcPtr usedContextVars = OCIO::Context::Create();

    OCIO::ConfigRcPtr cfg;
    OCIO_CHECK_NO_THROW(cfg = OCIO::Config::CreateFromStream(is)->createEditableCopy());
    cfg->setSearchPath(OCIO::GetTestFilesDir().c_str());
    OCIO_CHECK_NO_THROW(cfg->validate());

    OCIO::LookTransformRcPtr look = OCIO::LookTransform::Create();
    look->setSrc("cs1");
    look->setDst("cs3");
    usedContextVars = OCIO::Context::Create(); // New & empty instance.
    OCIO_CHECK_ASSERT(!OCIO::CollectContextVariables(*cfg.get(), *cfg->getCurrentContext(), *look, usedContextVars));
    OCIO_CHECK_EQUAL(0, usedContextVars->getNumStringVars());

    // Step 1 - Test each basic cases.

    look->setLooks("+look1");
    usedContextVars = OCIO::Context::Create(); // New & empty instance.
    OCIO_CHECK_ASSERT(OCIO::CollectContextVariables(*cfg.get(), *cfg->getCurrentContext(), *look, usedContextVars));
    OCIO_CHECK_EQUAL(1, usedContextVars->getNumStringVars());
    OCIO_CHECK_EQUAL(std::string("FILE1"), usedContextVars->getStringVarNameByIndex(0));
    OCIO_CHECK_EQUAL(std::string("cdl_test1.cc"), usedContextVars->getStringVarByIndex(0));

    look->setLooks("-look2");
    usedContextVars = OCIO::Context::Create(); // New & empty instance.
    OCIO_CHECK_ASSERT(OCIO::CollectContextVariables(*cfg.get(), *cfg->getCurrentContext(), *look, usedContextVars));
    OCIO_CHECK_EQUAL(1, usedContextVars->getNumStringVars());
    OCIO_CHECK_EQUAL(std::string("FILE1"), usedContextVars->getStringVarNameByIndex(0));
    OCIO_CHECK_EQUAL(std::string("cdl_test1.cc"), usedContextVars->getStringVarByIndex(0));

    look->setLooks("look3");
    usedContextVars = OCIO::Context::Create(); // New & empty instance.
    OCIO_CHECK_ASSERT(!OCIO::CollectContextVariables(*cfg.get(), *cfg->getCurrentContext(), *look, usedContextVars));
    OCIO_CHECK_EQUAL(0, usedContextVars->getNumStringVars());

    look->setLooks("+look4");
    usedContextVars = OCIO::Context::Create(); // New & empty instance.
    OCIO_CHECK_ASSERT(OCIO::CollectContextVariables(*cfg.get(), *cfg->getCurrentContext(), *look, usedContextVars));
    OCIO_CHECK_EQUAL(1, usedContextVars->getNumStringVars());
    OCIO_CHECK_EQUAL(std::string("FILE2"), usedContextVars->getStringVarNameByIndex(0));
    OCIO_CHECK_EQUAL(std::string("cdl_test1.cc"), usedContextVars->getStringVarByIndex(0));


    // Step 2 - Test with several looks.

    look->setLooks("look3, -look1");
    usedContextVars = OCIO::Context::Create(); // New & empty instance.
    OCIO_CHECK_ASSERT(OCIO::CollectContextVariables(*cfg.get(), *cfg->getCurrentContext(), *look, usedContextVars));
    OCIO_CHECK_EQUAL(1, usedContextVars->getNumStringVars());
    OCIO_CHECK_EQUAL(std::string("FILE1"), usedContextVars->getStringVarNameByIndex(0));
    OCIO_CHECK_EQUAL(std::string("cdl_test1.cc"), usedContextVars->getStringVarByIndex(0));

    look->setLooks("look3, -look2, +look4");
    usedContextVars = OCIO::Context::Create(); // New & empty instance.
    OCIO_CHECK_ASSERT(OCIO::CollectContextVariables(*cfg.get(), *cfg->getCurrentContext(), *look, usedContextVars));
    OCIO_CHECK_EQUAL(2, usedContextVars->getNumStringVars());
    OCIO_CHECK_EQUAL(std::string("FILE1"), usedContextVars->getStringVarNameByIndex(0));
    OCIO_CHECK_EQUAL(std::string("cdl_test1.cc"), usedContextVars->getStringVarByIndex(0));
    OCIO_CHECK_EQUAL(std::string("FILE2"), usedContextVars->getStringVarNameByIndex(1));
    OCIO_CHECK_EQUAL(std::string("cdl_test1.cc"), usedContextVars->getStringVarByIndex(1));}


OCIO_ADD_TEST(LookTransform, inverse_look_transform)
{
    // Test inversion of the transform containing a look.

    constexpr const char * OCIO_CONFIG{ R"(
ocio_profile_version: 2

search_path: luts

roles:
  default: raw

displays:
  sRGB:
    - !<View> {name: Raw, colorspace: raw}

looks:
  - !<Look>
    name: look1
    process_space: log
    transform: !<CDLTransform> {sat: 0.8}

colorspaces:
  - !<ColorSpace>
    name: raw
    family: raw
    bitdepth: 32f
    isdata: false

  - !<ColorSpace>
    name: log
    to_scene_reference: !<LogTransform> {base: 2, direction: inverse}

  - !<ColorSpace>
    name: vd
    from_scene_reference: !<ExponentTransform> {value: [2.4, 2.4, 2.4, 1], direction: inverse}

  - !<ColorSpace>
    name: vd_graded
    from_scene_reference: !<LookTransform> {src: raw, dst: vd, looks: look1}

  - !<ColorSpace>
    name: vd_graded_inverse
    to_scene_reference: !<LookTransform> {src: raw, dst: vd, looks: look1, direction: inverse}

)" };

    std::istringstream is;
    is.str(OCIO_CONFIG);

    OCIO::ConstConfigRcPtr config;
    OCIO_CHECK_NO_THROW(config = OCIO::Config::CreateFromStream(is));
    OCIO_CHECK_NO_THROW(config->validate());

    OCIO::ConstColorSpaceRcPtr srcColorSpace;
    OCIO_CHECK_NO_THROW(srcColorSpace = config->getColorSpace("raw"));
    OCIO::ConstColorSpaceRcPtr dstColorSpace;
    OCIO_CHECK_NO_THROW(dstColorSpace = config->getColorSpace("vd_graded"));

    OCIO::OpRcPtrVec ops;
    OCIO_CHECK_NO_THROW(BuildColorSpaceOps(ops, *config, config->getCurrentContext(),
                                           srcColorSpace, dstColorSpace, true));
    OCIO_CHECK_NO_THROW(ops.validate());
    OCIO_REQUIRE_EQUAL(ops.size(), 11);
    OCIO::ConstOpRcPtr op = ops[0];
    OCIO_CHECK_ASSERT(op->isNoOpType());
    op = ops[1];
    OCIO_CHECK_ASSERT(op->isNoOpType());
    op = ops[2]; // raw to log
    OCIO_REQUIRE_EQUAL(op->data()->getType(), OCIO::OpData::LogType);
    auto lg = OCIO_DYNAMIC_POINTER_CAST<const OCIO::LogOpData>(op->data());
    OCIO_CHECK_ASSERT(lg);
    OCIO_CHECK_EQUAL(lg->getDirection(), OCIO::TRANSFORM_DIR_FORWARD);
    op = ops[3];
    OCIO_CHECK_ASSERT(op->isNoOpType());
    op = ops[4];
    OCIO_CHECK_ASSERT(op->isNoOpType());
    op = ops[5];  // look
    OCIO_REQUIRE_EQUAL(op->data()->getType(), OCIO::OpData::CDLType);
    auto cdl = OCIO_DYNAMIC_POINTER_CAST<const OCIO::CDLOpData>(op->data());
    OCIO_CHECK_ASSERT(cdl);
    OCIO_CHECK_EQUAL(cdl->getDirection(), OCIO::TRANSFORM_DIR_FORWARD);
    op = ops[6];
    OCIO_CHECK_ASSERT(op->isNoOpType());
    op = ops[7]; // log to raw
    OCIO_REQUIRE_EQUAL(op->data()->getType(), OCIO::OpData::LogType);
    lg = OCIO_DYNAMIC_POINTER_CAST<const OCIO::LogOpData>(op->data());
    OCIO_CHECK_ASSERT(lg);
    OCIO_CHECK_EQUAL(lg->getDirection(), OCIO::TRANSFORM_DIR_INVERSE);
    op = ops[8]; // raw to vd
    OCIO_REQUIRE_EQUAL(op->data()->getType(), OCIO::OpData::GammaType);
    auto gm = OCIO_DYNAMIC_POINTER_CAST<const OCIO::GammaOpData>(op->data());
    OCIO_CHECK_ASSERT(gm);
    OCIO_CHECK_EQUAL(gm->getDirection(), OCIO::TRANSFORM_DIR_INVERSE);
    op = ops[9];
    OCIO_CHECK_ASSERT(op->isNoOpType());
    op = ops[10];
    OCIO_CHECK_ASSERT(op->isNoOpType());

    // Test in inverse direction.
    ops.clear();
    OCIO_CHECK_NO_THROW(BuildColorSpaceOps(ops, *config, config->getCurrentContext(),
                                           dstColorSpace, srcColorSpace, true));
    OCIO_REQUIRE_EQUAL(ops.size(), 11);
    OCIO_CHECK_NO_THROW(ops.validate());
    op = ops[0];
    OCIO_CHECK_ASSERT(op->isNoOpType());
    op = ops[1];
    OCIO_CHECK_ASSERT(op->isNoOpType());
    op = ops[2]; // vd to raw
    OCIO_REQUIRE_EQUAL(op->data()->getType(), OCIO::OpData::GammaType);
    gm = OCIO_DYNAMIC_POINTER_CAST<const OCIO::GammaOpData>(op->data());
    OCIO_CHECK_ASSERT(gm);
    OCIO_CHECK_EQUAL(gm->getDirection(), OCIO::TRANSFORM_DIR_FORWARD);
    op = ops[3]; // raw to log
    OCIO_REQUIRE_EQUAL(op->data()->getType(), OCIO::OpData::LogType);
    lg = OCIO_DYNAMIC_POINTER_CAST<const OCIO::LogOpData>(op->data());
    OCIO_CHECK_ASSERT(lg);
    OCIO_CHECK_EQUAL(lg->getDirection(), OCIO::TRANSFORM_DIR_FORWARD);
    op = ops[4];
    OCIO_CHECK_ASSERT(op->isNoOpType());
    op = ops[5];
    OCIO_CHECK_ASSERT(op->isNoOpType());
    op = ops[6]; // look
    OCIO_REQUIRE_EQUAL(op->data()->getType(), OCIO::OpData::CDLType);
    cdl = OCIO_DYNAMIC_POINTER_CAST<const OCIO::CDLOpData>(op->data());
    OCIO_CHECK_ASSERT(cdl);
    OCIO_CHECK_EQUAL(cdl->getDirection(), OCIO::TRANSFORM_DIR_INVERSE);
    op = ops[7];
    OCIO_CHECK_ASSERT(op->isNoOpType());
    op = ops[8]; // log to raw
    OCIO_REQUIRE_EQUAL(op->data()->getType(), OCIO::OpData::LogType);
    lg = OCIO_DYNAMIC_POINTER_CAST<const OCIO::LogOpData>(op->data());
    OCIO_CHECK_ASSERT(lg);
    OCIO_CHECK_EQUAL(lg->getDirection(), OCIO::TRANSFORM_DIR_INVERSE);
    op = ops[9];
    OCIO_CHECK_ASSERT(op->isNoOpType());
    op = ops[10];
    OCIO_CHECK_ASSERT(op->isNoOpType());

    // Generated ops for vd_graded_inverse should be identical to the above
    // (only difference being that it's defined using to_scene_reference and inverse
    // look transform direction instead of from_scene_reference)
    OCIO::ConstColorSpaceRcPtr dstColorSpaceInv;
    OCIO_CHECK_NO_THROW(dstColorSpaceInv = config->getColorSpace("vd_graded_inverse"));

    OCIO::OpRcPtrVec ops2;
    OCIO_CHECK_NO_THROW(BuildColorSpaceOps(ops2, *config, config->getCurrentContext(),
                                           dstColorSpaceInv, srcColorSpace, true));
    OCIO_REQUIRE_EQUAL(ops2.size(), ops.size());
    OCIO_CHECK_NO_THROW(ops2.validate());
    for (std::size_t i = 0; i < ops2.size(); ++i)
    {
      OCIO::ConstOpRcPtr op = ops[i];
      OCIO::ConstOpRcPtr op2 = ops2[i];
      OCIO_REQUIRE_ASSERT(*op->data() == *op2->data());
    }
}

namespace
{

// -------------------------------------------------------------------------------------------------
// Integration tests for choosing one Look option (the "a | b, -c" syntax) and executing it as a
// complete, self-consistent color chain.
//
// The expectations below are deliberately not taken from the implementation.  They are derived
// from two independent sources:
//
//   1. The look-option contract: the options are tried from left to right, the first one that can
//      be fully built wins (a missing file is what makes an option unavailable), a partially
//      built option is discarded entirely, the chosen option is then executed as written, and an
//      inverse direction reverses the tokens of the *chosen* option while keeping the option
//      priority order.
//
//   2. Elementary color relationships: every color space is defined as
//      value_in_reference = value + offset, so a conversion a->b is "add offset(a), subtract
//      offset(b)", and every Look is a per-channel offset (its inverse being the opposite
//      offset).  The expected color is therefore computed by composing plain arithmetic.
//
// Each check also derives, through the same arithmetic, the color that a different option would
// produce, and asserts that the two differ.  This makes the numeric assertion able to fail when an
// implementation reports the right Look names but leaves color operations from another option
// (or from the other direction) in the built chain.
// -------------------------------------------------------------------------------------------------

using Rgb3 = std::array<double, 3>;

constexpr double kEps = 1e-6;

const Rgb3 g_src_off    { 0.001, 0.002, 0.003 };
const Rgb3 g_dst_off    { 0.011, 0.012, 0.013 };
const Rgb3 g_ps_lut_off { 0.021, 0.022, 0.023 };
const Rgb3 g_ps_warm_off{ 0.031, 0.032, 0.033 };
const Rgb3 g_ps_cool_off{ 0.041, 0.042, 0.043 };
const Rgb3 g_ps_gold_off{ 0.051, 0.052, 0.053 };
const Rgb3 g_ps_inv_off { 0.061, 0.062, 0.063 };

Rgb3 Add(const Rgb3 & a, const Rgb3 & b)
{
    return { a[0] + b[0], a[1] + b[1], a[2] + b[2] };
}

Rgb3 Sub(const Rgb3 & a, const Rgb3 & b)
{
    return { a[0] - b[0], a[1] - b[1], a[2] - b[2] };
}

Rgb3 Neg(const Rgb3 & a)
{
    return { -a[0], -a[1], -a[2] };
}

const Rgb3 & ColorSpaceOffset(const std::string & cs)
{
    if (cs == "src")     return g_src_off;
    if (cs == "dst")     return g_dst_off;
    if (cs == "ps_lut")  return g_ps_lut_off;
    if (cs == "ps_warm") return g_ps_warm_off;
    if (cs == "ps_cool") return g_ps_cool_off;
    if (cs == "ps_gold") return g_ps_gold_off;
    if (cs == "ps_inv")  return g_ps_inv_off;
    throw std::runtime_error("Unknown color space in expected-color model: " + cs);
}

// Conversions are the elementary relations defined by the config: each color space carries a
// constant offset to the scene reference.
Rgb3 ToReference(const std::string & cs, const Rgb3 & rgb)
{
    return Add(rgb, ColorSpaceOffset(cs));
}

Rgb3 FromReference(const std::string & cs, const Rgb3 & rgb)
{
    return Sub(rgb, ColorSpaceOffset(cs));
}

Rgb3 Convert(const std::string & srcCS, const std::string & dstCS, const Rgb3 & rgb)
{
    return FromReference(dstCS, ToReference(srcCS, rgb));
}

// The two matrix LUT assets used by the "lutLook" look, written out independently of OCIO.
// matrix_offsets_example.ctf is a 3x4 matrix (row-major, 4th column is the offset).
void ApplyLutForward(const Rgb3 & in, Rgb3 & out)
{
    const double m[3][4] = {
        {  3.24000, -1.53700, -0.49850, 1.0 },
        { -0.96930,  1.87600,  0.04156, 2.0 },
        {  0.05560, -0.20400,  1.05730, 3.0 } };

    for (int i = 0; i < 3; ++i)
    {
        out[i] = m[i][0] * in[0] + m[i][1] * in[1] + m[i][2] * in[2] + m[i][3];
    }
}

// matrix_example_1_3_offsets.ctf (same matrix, different column of offsets).
void ApplyLutInverse(const Rgb3 & in, Rgb3 & out)
{
    const double m[3][4] = {
        {  3.24000, -1.53700, -0.49850, 0.1 },
        { -0.96930,  1.87600,  0.04156, 0.2 },
        {  0.05560, -0.20400,  1.05730, 0.3 } };

    for (int i = 0; i < 3; ++i)
    {
        out[i] = m[i][0] * in[0] + m[i][1] * in[1] + m[i][2] * in[2] + m[i][3];
    }
}

struct LookStep
{
    std::string m_name;
    // The direction the Look is executed in as part of the chain.
    bool m_inverse{ false };
};

std::string LookProcessSpace(const std::string & look)
{
    if (look == "lutLook")      return "ps_lut";
    if (look == "warmLook")     return "ps_warm";
    if (look == "coolLook")     return "ps_cool";
    if (look == "goldLook")     return "ps_gold";
    if (look == "invOnlyLook")  return "ps_inv";
    throw std::runtime_error("Unknown look in expected-color model: " + look);
}

Rgb3 ApplyLook(const std::string & look, bool inverse, const Rgb3 & rgb)
{
    if (look == "lutLook")
    {
        Rgb3 out;
        if (inverse) { ApplyLutInverse(rgb, out); }
        else         { ApplyLutForward(rgb, out); }
        return out;
    }

    // These looks use an offset transform and an explicit inverse_transform that is the opposite
    // offset, so executing the look in either direction is an offset in that direction.
    Rgb3 offset;
    if (look == "warmLook")     { offset = { 0.10,  0.15,  0.20 }; }
    else if (look == "coolLook"){ offset = { 0.30, -0.10,  0.05 }; }
    else if (look == "goldLook"){ offset = { 0.50,  0.40,  0.30 }; }
    else if (look == "invOnlyLook")
    {
        // invOnlyLook has no usable forward transform (its file is missing); the only declared
        // transform is the inverse_transform, used as-is when the look runs in reverse.
        if (!inverse)
        {
            throw std::runtime_error("invOnlyLook cannot run forward in the expected-color model");
        }
        return Add(rgb, Rgb3{ 0.25, 0.35, 0.45 });
    }
    else
    {
        throw std::runtime_error("Unknown offset look in expected-color model: " + look);
    }

    return Add(rgb, inverse ? Neg(offset) : offset);
}

// The color produced by executing the given steps, starting in startCS and ending in endCS.
Rgb3 ExpectedColor(const std::string & startCS,
                   const std::vector<LookStep> & steps,
                   const std::string & endCS,
                   const Rgb3 & rgb)
{
    std::string currentCS = startCS;
    Rgb3 current = rgb;
    for (const auto & step : steps)
    {
        const std::string processCS = LookProcessSpace(step.m_name);
        current = Convert(currentCS, processCS, current);
        current = ApplyLook(step.m_name, step.m_inverse, current);
        currentCS = processCS;
    }
    return Convert(currentCS, endCS, current);
}

// The transforms a conforming implementation must report for the given steps, as a flat list of
// transform names (an empty name stands for the Look's file transform, which has no name).
std::vector<std::string> ExpectedTransformNames(const std::string & startCS,
                                                const std::vector<LookStep> & steps,
                                                const std::string & endCS)
{
    std::vector<std::string> names;
    std::string currentCS = startCS;
    for (const auto & step : steps)
    {
        const std::string processCS = LookProcessSpace(step.m_name);
        if (processCS != currentCS)
        {
            names.push_back(currentCS + " to ref");
            names.push_back(processCS + " from ref");
        }
        if (step.m_name == "lutLook")
        {
            names.push_back(""); // The file transform is not named.
        }
        else
        {
            names.push_back(step.m_inverse ? step.m_name + " inv" : step.m_name + " fwd");
        }
        currentCS = processCS;
    }
    if (endCS != currentCS)
    {
        names.push_back(currentCS + " to ref");
        names.push_back(endCS + " from ref");
    }
    return names;
}

// The Look names a conforming implementation must report: the chosen option's tokens, in the
// order in which they were executed ("-" prefix for a Look executed in the inverse direction).
std::vector<std::string> ExpectedLookNames(const std::vector<LookStep> & steps)
{
    std::vector<std::string> names;
    for (const auto & step : steps)
    {
        names.push_back(step.m_inverse ? "-" + step.m_name : step.m_name);
    }
    return names;
}

constexpr const char * kIntegrationConfig{ R"(
ocio_profile_version: 2

search_path: '${SEARCH_PATH}'

environment:
  LOOK_LUT: missing_look_lut.ctf
  LOOK_LUT_INV: missing_look_lut_inverse.ctf
  LOOK_ALWAYS_MISSING: missing_always.ctf

roles:
  default: src

displays:
  sRGB:
    - !<View> {name: Raw, colorspace: src}
  grade:
    - !<View> {name: alternates, colorspace: dst, looks: "lutLook | warmLook, -coolLook | goldLook"}

looks:
  - !<Look>
    name: lutLook
    process_space: ps_lut
    transform: !<FileTransform> {src: $LOOK_LUT}
    inverse_transform: !<FileTransform> {src: $LOOK_LUT_INV}

  - !<Look>
    name: warmLook
    process_space: ps_warm
    transform: !<MatrixTransform> {name: warmLook fwd, offset: [0.10, 0.15, 0.20, 0]}
    inverse_transform: !<MatrixTransform> {name: warmLook inv, offset: [-0.10, -0.15, -0.20, 0]}

  - !<Look>
    name: coolLook
    process_space: ps_cool
    transform: !<MatrixTransform> {name: coolLook fwd, offset: [0.30, -0.10, 0.05, 0]}
    inverse_transform: !<MatrixTransform> {name: coolLook inv, offset: [-0.30, 0.10, -0.05, 0]}

  - !<Look>
    name: goldLook
    process_space: ps_gold
    transform: !<MatrixTransform> {name: goldLook fwd, offset: [0.50, 0.40, 0.30, 0]}
    inverse_transform: !<MatrixTransform> {name: goldLook inv, offset: [-0.50, -0.40, -0.30, 0]}

  - !<Look>
    name: invOnlyLook
    process_space: ps_inv
    transform: !<FileTransform> {src: $LOOK_ALWAYS_MISSING}
    inverse_transform: !<MatrixTransform> {name: invOnlyLook inv, offset: [0.25, 0.35, 0.45, 0]}

colorspaces:
  - !<ColorSpace>
    name: src
    to_scene_reference: !<MatrixTransform> {name: src to ref, offset: [0.001, 0.002, 0.003, 0]}
    from_scene_reference: !<MatrixTransform> {name: src from ref, offset: [-0.001, -0.002, -0.003, 0]}

  - !<ColorSpace>
    name: dst
    to_scene_reference: !<MatrixTransform> {name: dst to ref, offset: [0.011, 0.012, 0.013, 0]}
    from_scene_reference: !<MatrixTransform> {name: dst from ref, offset: [-0.011, -0.012, -0.013, 0]}

  - !<ColorSpace>
    name: ps_lut
    to_scene_reference: !<MatrixTransform> {name: ps_lut to ref, offset: [0.021, 0.022, 0.023, 0]}
    from_scene_reference: !<MatrixTransform> {name: ps_lut from ref, offset: [-0.021, -0.022, -0.023, 0]}

  - !<ColorSpace>
    name: ps_warm
    to_scene_reference: !<MatrixTransform> {name: ps_warm to ref, offset: [0.031, 0.032, 0.033, 0]}
    from_scene_reference: !<MatrixTransform> {name: ps_warm from ref, offset: [-0.031, -0.032, -0.033, 0]}

  - !<ColorSpace>
    name: ps_cool
    to_scene_reference: !<MatrixTransform> {name: ps_cool to ref, offset: [0.041, 0.042, 0.043, 0]}
    from_scene_reference: !<MatrixTransform> {name: ps_cool from ref, offset: [-0.041, -0.042, -0.043, 0]}

  - !<ColorSpace>
    name: ps_gold
    to_scene_reference: !<MatrixTransform> {name: ps_gold to ref, offset: [0.051, 0.052, 0.053, 0]}
    from_scene_reference: !<MatrixTransform> {name: ps_gold from ref, offset: [-0.051, -0.052, -0.053, 0]}

  - !<ColorSpace>
    name: ps_inv
    to_scene_reference: !<MatrixTransform> {name: ps_inv to ref, offset: [0.061, 0.062, 0.063, 0]}
    from_scene_reference: !<MatrixTransform> {name: ps_inv from ref, offset: [-0.061, -0.062, -0.063, 0]}
)" };

// Build the integration config.  The LUT asset variables provided in the environment config are
// the defaults; the caller overrides them through the returned context to switch the LUT assets
// between "available" and "missing".
OCIO::ConstConfigRcPtr CreateIntegrationConfig(OCIO::ConstContextRcPtr & context)
{
    std::string configText{ kIntegrationConfig };
    const std::string placeholder{ "${SEARCH_PATH}" };
    const auto pos = configText.find(placeholder);
    if (pos != std::string::npos)
    {
        configText.replace(pos, placeholder.size(), OCIO::GetTestFilesDir());
    }

    std::istringstream is;
    is.str(configText);

    OCIO::ConstConfigRcPtr config;
    OCIO_CHECK_NO_THROW(config = OCIO::Config::CreateFromStream(is));
    OCIO_CHECK_NO_THROW(config->validate());

    context = config->getCurrentContext();
    OCIO_CHECK_ASSERT(context);

    return config;
}

// Switch the LUT asset variables.  An empty string selects a file that does not exist, which is
// how an option is made unavailable.
void SetLutAssets(OCIO::ConstContextRcPtr & context,
                  const std::string & forwardLut,
                  const std::string & inverseLut)
{
    const std::string missingForward{ "missing_look_lut.ctf" };
    const std::string missingInverse{ "missing_look_lut_inverse.ctf" };

    auto editable = context->createEditableCopy();
    editable->setStringVar("LOOK_LUT",
                           (forwardLut.empty() ? missingForward : forwardLut).c_str());
    editable->setStringVar("LOOK_LUT_INV",
                           (inverseLut.empty() ? missingInverse : inverseLut).c_str());
    context = editable;
}

const char * kAvailableLut{ "matrix_offsets_example.ctf" };
const char * kAvailableInverseLut{ "matrix_example_1_3_offsets.ctf" };

// Runs a processor and checks the whole result against independently derived expectations:
//   - the Look names reported for the processor,
//   - the flat list of transforms in the built chain,
//   - the color produced for one pixel.
// The 'rejected' steps describe a different option of the same look string; its expected color
// must differ from the expected color, otherwise the test could not tell the options apart.
void CheckLookOptionResult(OCIO::ConstProcessorRcPtr processor,
                           const std::string & startCS,
                           const std::vector<LookStep> & chosen,
                           const std::string & endCS,
                           const Rgb3 & pixel,
                           const std::vector<LookStep> & rejected,
                           unsigned line)
{
    OCIO_REQUIRE_ASSERT_FROM(processor, line);

    // 1. The selected option is reported.
    const std::vector<std::string> expectedLooks = ExpectedLookNames(chosen);
    auto metadata = processor->getProcessorMetadata();
    OCIO_REQUIRE_EQUAL_FROM(metadata->getNumLooks(), (int)expectedLooks.size(), line);
    for (int i = 0; i < metadata->getNumLooks(); ++i)
    {
        OCIO_CHECK_EQUAL_FROM(std::string(metadata->getLook(i)), expectedLooks[i], line);
    }

    // 2. The color operations come from the selected option only.
    const std::vector<std::string> expectedNames = ExpectedTransformNames(startCS, chosen, endCS);
    auto group = processor->createGroupTransform();
    OCIO_REQUIRE_EQUAL_FROM(group->getNumTransforms(), (int)expectedNames.size(), line);
    for (int i = 0; i < group->getNumTransforms(); ++i)
    {
        auto matrix = OCIO_DYNAMIC_POINTER_CAST<OCIO::MatrixTransform>(group->getTransform(i));
        if (matrix)
        {
            OCIO_CHECK_EQUAL_FROM(std::string(matrix->getFormatMetadata().getName()),
                                  expectedNames[i], line);
        }
        else
        {
            // The unnamed entry is the LUT file transform of the selected option.
            OCIO_CHECK_EQUAL_FROM(expectedNames[i], std::string(""), line);
        }
    }

    // 3. The actual colors obey the selected option's process spaces and directions.
    const Rgb3 expected = ExpectedColor(startCS, chosen, endCS, pixel);
    if (!rejected.empty())
    {
        // Guard against a test that could not tell the options apart.
        const Rgb3 rejectedColor = ExpectedColor(startCS, rejected, endCS, pixel);
        OCIO_CHECK_ASSERT_FROM(std::fabs(expected[0] - rejectedColor[0]) > 1e-3 ||
                               std::fabs(expected[1] - rejectedColor[1]) > 1e-3 ||
                               std::fabs(expected[2] - rejectedColor[2]) > 1e-3, line);
    }

    float rgba[] = { (float)pixel[0], (float)pixel[1], (float)pixel[2], 1.0f };
    processor->getDefaultCPUProcessor()->applyRGBA(rgba);
    OCIO_CHECK_CLOSE_FROM(rgba[0], (float)expected[0], kEps, line);
    OCIO_CHECK_CLOSE_FROM(rgba[1], (float)expected[1], kEps, line);
    OCIO_CHECK_CLOSE_FROM(rgba[2], (float)expected[2], kEps, line);
    OCIO_CHECK_CLOSE_FROM(rgba[3], 1.0f, kEps, line);
}

const Rgb3 kPixel{ 0.25, 0.5, 0.75 };

// The look string used by the LookTransform tests.  Option 1 is a single Look whose forward
// transform is a LUT file; option 2 is a chain of two Looks, the second executed in reverse;
// option 3 is a single Look that is not used when the previous options are available.
const char * kAlternates{ "lutLook | warmLook, -coolLook | goldLook" };

OCIO::LookTransformRcPtr CreateAlternatesLookTransform(OCIO::TransformDirection dir)
{
    auto lookTransform = OCIO::LookTransform::Create();
    lookTransform->setSrc("src");
    lookTransform->setDst("dst");
    lookTransform->setLooks(kAlternates);
    lookTransform->setDirection(dir);
    return lookTransform;
}

} // anon namespace


OCIO_ADD_TEST(LookTransform, alternate_option_first_available)
{
    // The first option whose resources are all available must be selected, and its LUT must be
    // the one applied.
    OCIO::ConstContextRcPtr context;
    OCIO::ConstConfigRcPtr config = CreateIntegrationConfig(context);
    SetLutAssets(context, kAvailableLut, kAvailableInverseLut);

    const std::vector<LookStep> chosen{ { "lutLook", false } };
    const std::vector<LookStep> rejected{ { "warmLook", false }, { "coolLook", true } };

    auto lookTransform = CreateAlternatesLookTransform(OCIO::TRANSFORM_DIR_FORWARD);
    OCIO::ConstProcessorRcPtr processor;
    OCIO_CHECK_NO_THROW(processor = config->getProcessor(context, lookTransform,
                                                         OCIO::TRANSFORM_DIR_FORWARD));
    CheckLookOptionResult(processor, "src", chosen, "dst", kPixel, rejected, __LINE__);

    // The color space after the looks is the process space of the selected Look.
    const char * resultCS = OCIO::LookTransform::GetLooksResultColorSpace(
        config, context, kAlternates);
    OCIO_CHECK_EQUAL(std::string(resultCS), std::string("ps_lut"));
}

OCIO_ADD_TEST(LookTransform, alternate_option_skips_unavailable_resource)
{
    // The first option cannot be built because its LUT file is missing.  The selected option
    // must be the next one, and no color operation of the skipped option may survive.
    OCIO::ConstContextRcPtr context;
    OCIO::ConstConfigRcPtr config = CreateIntegrationConfig(context);
    // Defaults already point at files that do not exist.

    const std::vector<LookStep> chosen{ { "warmLook", false }, { "coolLook", true } };
    const std::vector<LookStep> rejected{ { "lutLook", false } };

    auto lookTransform = CreateAlternatesLookTransform(OCIO::TRANSFORM_DIR_FORWARD);
    OCIO::ConstProcessorRcPtr processor;
    OCIO_CHECK_NO_THROW(processor = config->getProcessor(context, lookTransform,
                                                         OCIO::TRANSFORM_DIR_FORWARD));
    CheckLookOptionResult(processor, "src", chosen, "dst", kPixel, rejected, __LINE__);

    const char * resultCS = OCIO::LookTransform::GetLooksResultColorSpace(
        config, context, kAlternates);
    OCIO_CHECK_EQUAL(std::string(resultCS), std::string("ps_cool"));

    // The processor must not report the skipped Look nor its LUT file.
    auto metadata = processor->getProcessorMetadata();
    for (int i = 0; i < metadata->getNumLooks(); ++i)
    {
        OCIO_CHECK_NE(std::string(metadata->getLook(i)), std::string("lutLook"));
    }
    OCIO_CHECK_EQUAL(metadata->getNumFiles(), 0);
}

OCIO_ADD_TEST(LookTransform, alternate_option_inverse_reverses_chosen_option)
{
    // In the inverse direction the tokens of the *selected* option are reversed and each is
    // executed the other way; the option priority order itself must not change.
    OCIO::ConstContextRcPtr context;
    OCIO::ConstConfigRcPtr config = CreateIntegrationConfig(context);

    OCIO::LookTransformRcPtr lookTransform = CreateAlternatesLookTransform(
        OCIO::TRANSFORM_DIR_FORWARD);

    // With the LUT available, option 1 is selected in both directions.
    {
        SetLutAssets(context, kAvailableLut, kAvailableInverseLut);

        const std::vector<LookStep> chosen{ { "lutLook", true } };
        const std::vector<LookStep> rejected{ { "coolLook", false }, { "warmLook", true } };

        OCIO::ConstProcessorRcPtr processor;
        OCIO_CHECK_NO_THROW(processor = config->getProcessor(context, lookTransform,
                                                             OCIO::TRANSFORM_DIR_INVERSE));
        CheckLookOptionResult(processor, "dst", chosen, "src", kPixel, rejected, __LINE__);
    }

    // With the LUT missing, option 2 is selected in both directions, and it is reversed.
    {
        SetLutAssets(context, "", "");

        const std::vector<LookStep> chosen{ { "coolLook", false }, { "warmLook", true } };
        const std::vector<LookStep> rejected{ { "lutLook", true } };

        OCIO::ConstProcessorRcPtr processor;
        OCIO_CHECK_NO_THROW(processor = config->getProcessor(context, lookTransform,
                                                             OCIO::TRANSFORM_DIR_INVERSE));
        CheckLookOptionResult(processor, "dst", chosen, "src", kPixel, rejected, __LINE__);

        const char * resultCS = OCIO::LookTransform::GetLooksResultColorSpace(
            config, context, kAlternates);
        OCIO_CHECK_EQUAL(std::string(resultCS), std::string("ps_cool"));
    }
}

OCIO_ADD_TEST(LookTransform, alternate_option_direction_specific_availability)
{
    // Availability is evaluated in the requested direction: a Look whose forward transform file
    // is missing but whose explicit inverse transform is available is used when building the
    // inverse chain, and skipped when building the forward chain.
    OCIO::ConstContextRcPtr context;
    OCIO::ConstConfigRcPtr config = CreateIntegrationConfig(context);
    SetLutAssets(context, "", kAvailableInverseLut); // Forward asset missing, inverse present.

    auto lookTransform = CreateAlternatesLookTransform(OCIO::TRANSFORM_DIR_FORWARD);

    {
        const std::vector<LookStep> chosen{ { "warmLook", false }, { "coolLook", true } };
        const std::vector<LookStep> rejected{ { "lutLook", false } };

        OCIO::ConstProcessorRcPtr processor;
        OCIO_CHECK_NO_THROW(processor = config->getProcessor(context, lookTransform,
                                                             OCIO::TRANSFORM_DIR_FORWARD));
        CheckLookOptionResult(processor, "src", chosen, "dst", kPixel, rejected, __LINE__);
    }

    {
        const std::vector<LookStep> chosen{ { "lutLook", true } };
        const std::vector<LookStep> rejected{ { "coolLook", false }, { "warmLook", true } };

        OCIO::ConstProcessorRcPtr processor;
        OCIO_CHECK_NO_THROW(processor = config->getProcessor(context, lookTransform,
                                                             OCIO::TRANSFORM_DIR_INVERSE));
        CheckLookOptionResult(processor, "dst", chosen, "src", kPixel, rejected, __LINE__);
    }
}

OCIO_ADD_TEST(LookTransform, alternate_option_partial_failure_discards_option)
{
    // An option that starts building but then hits a missing file must be discarded as a whole;
    // the color chain may not keep the part that was already built.
    OCIO::ConstContextRcPtr context;
    OCIO::ConstConfigRcPtr config = CreateIntegrationConfig(context);

    auto lookTransform = OCIO::LookTransform::Create();
    lookTransform->setSrc("dst");
    lookTransform->setDst("dst");
    lookTransform->setLooks("warmLook, lutLook | -coolLook");

    const std::vector<LookStep> chosen{ { "coolLook", true } };
    const std::vector<LookStep> rejected{ { "warmLook", false }, { "lutLook", false } };

    OCIO::ConstProcessorRcPtr processor;
    OCIO_CHECK_NO_THROW(processor = config->getProcessor(context, lookTransform,
                                                         OCIO::TRANSFORM_DIR_FORWARD));
    CheckLookOptionResult(processor, "dst", chosen, "dst", kPixel, rejected, __LINE__);

    auto metadata = processor->getProcessorMetadata();
    OCIO_CHECK_EQUAL(metadata->getNumLooks(), 1);
    OCIO_CHECK_EQUAL(std::string(metadata->getLook(0)), std::string("-coolLook"));
}

OCIO_ADD_TEST(LookTransform, alternate_option_third_option)
{
    // Both of the first two options are unavailable, so the third one is executed.
    OCIO::ConstContextRcPtr context;
    OCIO::ConstConfigRcPtr config = CreateIntegrationConfig(context);

    auto lookTransform = OCIO::LookTransform::Create();
    lookTransform->setSrc("src");
    lookTransform->setDst("dst");
    lookTransform->setLooks("lutLook | warmLook, lutLook | goldLook");

    const std::vector<LookStep> chosen{ { "goldLook", false } };
    const std::vector<LookStep> rejected{ { "warmLook", false }, { "lutLook", false } };

    OCIO::ConstProcessorRcPtr processor;
    OCIO_CHECK_NO_THROW(processor = config->getProcessor(context, lookTransform,
                                                         OCIO::TRANSFORM_DIR_FORWARD));
    CheckLookOptionResult(processor, "src", chosen, "dst", kPixel, rejected, __LINE__);

    const char * resultCS = OCIO::LookTransform::GetLooksResultColorSpace(
        config, context, "lutLook | warmLook, lutLook | goldLook");
    OCIO_CHECK_EQUAL(std::string(resultCS), std::string("ps_gold"));
}

OCIO_ADD_TEST(LookTransform, alternate_option_inverse_only_transform)
{
    // A Look that can only run in reverse (its forward transform file is missing) is skipped for
    // the forward chain but is a valid choice for the inverse chain.
    OCIO::ConstContextRcPtr context;
    OCIO::ConstConfigRcPtr config = CreateIntegrationConfig(context);

    auto lookTransform = OCIO::LookTransform::Create();
    lookTransform->setSrc("src");
    lookTransform->setDst("dst");
    lookTransform->setLooks("invOnlyLook | warmLook");

    {
        const std::vector<LookStep> chosen{ { "warmLook", false } };
        // invOnlyLook has no forward transform, so there is no concrete rejected color; the
        // chain and metadata checks still distinguish the options.
        const std::vector<LookStep> rejected{};

        OCIO::ConstProcessorRcPtr processor;
        OCIO_CHECK_NO_THROW(processor = config->getProcessor(context, lookTransform,
                                                             OCIO::TRANSFORM_DIR_FORWARD));
        CheckLookOptionResult(processor, "src", chosen, "dst", kPixel, rejected, __LINE__);
    }

    {
        const std::vector<LookStep> chosen{ { "invOnlyLook", true } };
        const std::vector<LookStep> rejected{ { "warmLook", true } };

        OCIO::ConstProcessorRcPtr processor;
        OCIO_CHECK_NO_THROW(processor = config->getProcessor(context, lookTransform,
                                                             OCIO::TRANSFORM_DIR_INVERSE));
        CheckLookOptionResult(processor, "dst", chosen, "src", kPixel, rejected, __LINE__);
    }
}

OCIO_ADD_TEST(LookTransform, alternate_option_round_trip)
{
    // The forward and inverse processors built from the same alternate look string must be
    // inverse of one another when the selected option is the same in both directions.
    OCIO::ConstContextRcPtr context;
    OCIO::ConstConfigRcPtr config = CreateIntegrationConfig(context);

    auto lookTransform = CreateAlternatesLookTransform(OCIO::TRANSFORM_DIR_FORWARD);

    OCIO::ConstProcessorRcPtr forward;
    OCIO::ConstProcessorRcPtr inverse;
    OCIO_CHECK_NO_THROW(forward = config->getProcessor(context, lookTransform,
                                                       OCIO::TRANSFORM_DIR_FORWARD));
    OCIO_CHECK_NO_THROW(inverse = config->getProcessor(context, lookTransform,
                                                       OCIO::TRANSFORM_DIR_INVERSE));

    // Both directions must select the same option (option 2), reported with mirrored tokens.
    auto forwardMetadata = forward->getProcessorMetadata();
    auto inverseMetadata = inverse->getProcessorMetadata();
    OCIO_REQUIRE_EQUAL(forwardMetadata->getNumLooks(), 2);
    OCIO_REQUIRE_EQUAL(inverseMetadata->getNumLooks(), 2);
    OCIO_CHECK_EQUAL(std::string(forwardMetadata->getLook(0)), std::string("warmLook"));
    OCIO_CHECK_EQUAL(std::string(forwardMetadata->getLook(1)), std::string("-coolLook"));
    OCIO_CHECK_EQUAL(std::string(inverseMetadata->getLook(0)), std::string("coolLook"));
    OCIO_CHECK_EQUAL(std::string(inverseMetadata->getLook(1)), std::string("-warmLook"));

    float rgba[] = { (float)kPixel[0], (float)kPixel[1], (float)kPixel[2], 1.0f };
    forward->getDefaultCPUProcessor()->applyRGBA(rgba);
    const Rgb3 intermediate{ rgba[0], rgba[1], rgba[2] };
    inverse->getDefaultCPUProcessor()->applyRGBA(rgba);
    OCIO_CHECK_CLOSE(rgba[0], (float)kPixel[0], kEps);
    OCIO_CHECK_CLOSE(rgba[1], (float)kPixel[1], kEps);
    OCIO_CHECK_CLOSE(rgba[2], (float)kPixel[2], kEps);

    // Sanity check: the forward result is the independently derived color for option 2.
    const std::vector<LookStep> chosen{ { "warmLook", false }, { "coolLook", true } };
    const Rgb3 expected = ExpectedColor("src", chosen, "dst", kPixel);
    OCIO_CHECK_CLOSE(intermediate[0], (float)expected[0], kEps);
    OCIO_CHECK_CLOSE(intermediate[1], (float)expected[1], kEps);
    OCIO_CHECK_CLOSE(intermediate[2], (float)expected[2], kEps);
}

OCIO_ADD_TEST(LookTransform, alternate_option_all_unavailable)
{
    // When no option can be built the whole look fails; the error names each attempted option.
    OCIO::ConstContextRcPtr context;
    OCIO::ConstConfigRcPtr config = CreateIntegrationConfig(context);

    auto lookTransform = OCIO::LookTransform::Create();
    lookTransform->setSrc("src");
    lookTransform->setDst("dst");
    lookTransform->setLooks("lutLook | lutLook, warmLook");

    OCIO_CHECK_THROW_WHAT(config->getProcessor(context, lookTransform,
                                               OCIO::TRANSFORM_DIR_FORWARD),
                          OCIO::ExceptionMissingFile,
                          "(lutLook, warmLook)");

    // The same failure applies when asking for the color space resulting from the looks.
    OCIO_CHECK_THROW_WHAT(OCIO::LookTransform::GetLooksResultColorSpace(
                              config, context, "lutLook | lutLook, warmLook"),
                          OCIO::ExceptionMissingFile,
                          "(lutLook)");
}

OCIO_ADD_TEST(LookTransform, alternate_option_display_view)
{
    // The same selection and execution rules apply when the alternatives come from a view's
    // looks and are executed by a DisplayViewTransform.
    OCIO::ConstContextRcPtr context;
    OCIO::ConstConfigRcPtr config = CreateIntegrationConfig(context);

    const std::vector<LookStep> chosenFwd{ { "warmLook", false }, { "coolLook", true } };
    const std::vector<LookStep> rejectedFwd{ { "lutLook", false } };
    const std::vector<LookStep> chosenInv{ { "coolLook", false }, { "warmLook", true } };
    const std::vector<LookStep> rejectedInv{ { "lutLook", true } };

    OCIO::ConstProcessorRcPtr forward;
    OCIO_CHECK_NO_THROW(forward = config->getProcessor(context, "src", "grade", "alternates",
                                                       OCIO::TRANSFORM_DIR_FORWARD));
    CheckLookOptionResult(forward, "src", chosenFwd, "dst", kPixel, rejectedFwd, __LINE__);

    OCIO::ConstProcessorRcPtr inverse;
    OCIO_CHECK_NO_THROW(inverse = config->getProcessor(context, "src", "grade", "alternates",
                                                       OCIO::TRANSFORM_DIR_INVERSE));
    CheckLookOptionResult(inverse, "dst", chosenInv, "src", kPixel, rejectedInv, __LINE__);

    // With the LUT asset present, the display view selects the first option in both directions.
    SetLutAssets(context, kAvailableLut, kAvailableInverseLut);

    OCIO::ConstProcessorRcPtr lutForward;
    OCIO::ConstProcessorRcPtr lutInverse;
    OCIO_CHECK_NO_THROW(lutForward = config->getProcessor(context, "src", "grade", "alternates",
                                                          OCIO::TRANSFORM_DIR_FORWARD));
    OCIO_CHECK_NO_THROW(lutInverse = config->getProcessor(context, "src", "grade", "alternates",
                                                          OCIO::TRANSFORM_DIR_INVERSE));
    CheckLookOptionResult(lutForward, "src", { { "lutLook", false } }, "dst", kPixel,
                          chosenFwd, __LINE__);
    CheckLookOptionResult(lutInverse, "dst", { { "lutLook", true } }, "src", kPixel,
                          chosenInv, __LINE__);

    // The two LUT files are deliberately distinct so that each direction is proven to read its
    // own asset.  The round-trip is therefore verified on the offset-based option, which is
    // selected in both directions here.
    SetLutAssets(context, "", "");

    OCIO::ConstProcessorRcPtr offsetForward;
    OCIO::ConstProcessorRcPtr offsetInverse;
    OCIO_CHECK_NO_THROW(offsetForward = config->getProcessor(context, "src", "grade",
                                                             "alternates",
                                                             OCIO::TRANSFORM_DIR_FORWARD));
    OCIO_CHECK_NO_THROW(offsetInverse = config->getProcessor(context, "src", "grade",
                                                             "alternates",
                                                             OCIO::TRANSFORM_DIR_INVERSE));

    float rgba[] = { (float)kPixel[0], (float)kPixel[1], (float)kPixel[2], 1.0f };
    offsetForward->getDefaultCPUProcessor()->applyRGBA(rgba);
    offsetInverse->getDefaultCPUProcessor()->applyRGBA(rgba);
    OCIO_CHECK_CLOSE(rgba[0], (float)kPixel[0], kEps);
    OCIO_CHECK_CLOSE(rgba[1], (float)kPixel[1], kEps);
    OCIO_CHECK_CLOSE(rgba[2], (float)kPixel[2], kEps);
}
