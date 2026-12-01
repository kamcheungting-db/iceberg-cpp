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

#include "iceberg/util/checked_cast.h"
#include "iceberg/util/string_util.h"
#include "iceberg/view/view_metadata.h"

namespace iceberg {

ViewRequirement::~ViewRequirement() = default;

namespace view {

Status AssertViewUUID::Validate(const ViewMetadata* base) const {
  if (base == nullptr) {
    return CommitFailed("Requirement failed: current view metadata is missing");
  }
  if (uuid_.empty() || base->view_uuid.empty() ||
      !StringUtils::EqualsIgnoreCase(base->view_uuid, uuid_)) {
    return CommitFailed("Requirement failed: view UUID does not match, expected {} != {}",
                        uuid_, base->view_uuid);
  }
  return {};
}

bool AssertViewUUID::Equals(const ViewRequirement& other) const {
  if (other.kind() != Kind::kAssertViewUUID) {
    return false;
  }
  return uuid_ == internal::checked_cast<const AssertViewUUID&>(other).uuid_;
}

std::unique_ptr<ViewRequirement> AssertViewUUID::Clone() const {
  return std::make_unique<AssertViewUUID>(uuid_);
}

}  // namespace view
}  // namespace iceberg
