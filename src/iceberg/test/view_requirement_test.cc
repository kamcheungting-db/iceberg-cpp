/*
 * Licensed to the Apache Software Foundation (ASF) under one
 * or more contributor license agreements.  See the NOTICE file
 * distributed with this work for additional information
 * regarding copyright ownership.  The ASF licenses this file
 * to you under the Apache License, Version 2.0 (the
 * "License"); you may not use this file except in compliance
 * with the License.  You may obtain a copy of the License at
 *
 *   http://www.apache.org/licenses/LICENSE-2.0
 *
 * Unless required by applicable law or agreed to in writing,
 * software distributed under the License is distributed on an
 * "AS IS" BASIS, WITHOUT WARRANTIES OR CONDITIONS OF ANY
 * KIND, either express or implied.  See the License for the
 * specific language governing permissions and limitations
 * under the License.
 */

#include "iceberg/view/view_requirement.h"

#include <memory>
#include <string>
#include <string_view>

#include <gtest/gtest.h>

#include "iceberg/test/matchers.h"
#include "iceberg/view/view_metadata.h"

namespace iceberg {
namespace {

constexpr std::string_view kUuid = "fa6506c3-7681-40c8-86dc-e36561f83385";

TEST(ViewRequirementTest, AssertViewUuidMatchesIgnoringCase) {
  ViewMetadata base{.view_uuid = std::string(kUuid)};
  const view::AssertViewUUID requirement{std::string(kUuid)};
  EXPECT_EQ(requirement.kind(), ViewRequirement::Kind::kAssertViewUUID);
  EXPECT_EQ(requirement.uuid(), kUuid);
  EXPECT_THAT(requirement.Validate(&base), IsOk());
  base.view_uuid = "FA6506C3-7681-40C8-86DC-E36561F83385";
  EXPECT_THAT(requirement.Validate(&base), IsOk());
}

TEST(ViewRequirementTest, AssertViewUuidRejectsMismatchedAndMissingMetadata) {
  ViewMetadata base{.view_uuid = std::string(kUuid)};
  const view::AssertViewUUID requirement("fa6506c3-7681-40c8-86dc-e36561f83386");
  EXPECT_THAT(requirement.Validate(&base), IsError(ErrorKind::kCommitFailed));
  EXPECT_THAT(requirement.Validate(nullptr), IsError(ErrorKind::kCommitFailed));
  base.view_uuid.clear();
  EXPECT_THAT(requirement.Validate(&base), IsError(ErrorKind::kCommitFailed));
  EXPECT_THAT(view::AssertViewUUID("").Validate(&base),
              IsError(ErrorKind::kCommitFailed));
}

TEST(ViewRequirementTest, AssertViewUuidDoesNotStrictlyValidateExistingMetadata) {
  ViewMetadata base{.view_uuid = "legacy-uuid"};
  EXPECT_THAT(base.Validate(), IsError(ErrorKind::kValidationFailed));
  EXPECT_THAT(view::AssertViewUUID("legacy-uuid").Validate(&base), IsOk());
  EXPECT_EQ(base.view_uuid, "legacy-uuid");
}

TEST(ViewRequirementTest, EqualityAndClonePreserveTheRequirement) {
  const std::unique_ptr<ViewRequirement> requirement =
      std::make_unique<view::AssertViewUUID>(std::string(kUuid));
  const auto copy = requirement->Clone();
  EXPECT_NE(requirement.get(), copy.get());
  EXPECT_EQ(copy->kind(), requirement->kind());
  EXPECT_EQ(*requirement, *copy);
  EXPECT_EQ(*requirement, view::AssertViewUUID(std::string(kUuid)));
  EXPECT_NE(*requirement, view::AssertViewUUID("other-uuid"));
}

}  // namespace
}  // namespace iceberg
