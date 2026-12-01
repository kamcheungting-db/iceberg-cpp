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

#pragma once

/// \file iceberg/view/view_requirement.h
/// Optimistic concurrency requirements for Iceberg view commits.

#include <cstdint>
#include <memory>
#include <string>
#include <utility>

#include "iceberg/iceberg_export.h"
#include "iceberg/result.h"
#include "iceberg/view/type_fwd.h"

namespace iceberg {

/// \brief A condition checked against the current metadata before a view commit.
class ICEBERG_EXPORT ViewRequirement {
 public:
  enum class Kind : uint8_t { kAssertViewUUID };

  virtual ~ViewRequirement();

  virtual Kind kind() const = 0;

  /// \brief Check a requirement; nullptr means the view metadata is missing.
  /// \return Success or kCommitFailed when the requirement is not met.
  virtual Status Validate(const ViewMetadata* base) const = 0;

  virtual bool Equals(const ViewRequirement& other) const = 0;

  virtual std::unique_ptr<ViewRequirement> Clone() const = 0;

  friend bool operator==(const ViewRequirement& lhs, const ViewRequirement& rhs) {
    return lhs.Equals(rhs);
  }
};

namespace view {

/// \brief Require the view UUID to match, ignoring letter case as for tables.
class ICEBERG_EXPORT AssertViewUUID : public ViewRequirement {
 public:
  explicit AssertViewUUID(std::string uuid) : uuid_(std::move(uuid)) {}

  const std::string& uuid() const { return uuid_; }

  Kind kind() const override { return Kind::kAssertViewUUID; }

  Status Validate(const ViewMetadata* base) const override;

  bool Equals(const ViewRequirement& other) const override;

  std::unique_ptr<ViewRequirement> Clone() const override;

 private:
  std::string uuid_;
};

}  // namespace view
}  // namespace iceberg
