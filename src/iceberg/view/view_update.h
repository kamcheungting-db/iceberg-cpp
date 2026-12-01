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

/// \file iceberg/view/view_update.h
/// Metadata update operations for Iceberg views.

#include <cstdint>
#include <memory>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <utility>

#include "iceberg/iceberg_export.h"
#include "iceberg/result.h"
#include "iceberg/type_fwd.h"
#include "iceberg/view/type_fwd.h"

namespace iceberg {

/// \brief A change to view metadata.
/// Validation checks this operation without modifying or strictly revalidating
/// the base metadata. This permits updates to metadata loaded from older writers.
class ICEBERG_EXPORT ViewUpdate {
 public:
  enum class Kind : uint8_t {
    kAssignUUID,
    kUpgradeFormatVersion,
    kAddSchema,
    kSetLocation,
    kSetProperties,
    kRemoveProperties,
    kAddViewVersion,
    kSetCurrentViewVersion,
  };

  /// In a version's schema ID or a set-current-view-version update, -1 selects
  /// the last schema or version added in the same commit. The builder resolves
  /// this placeholder and validates the resolved operation before applying it.
  static constexpr int32_t kLastAddedId = -1;

  virtual ~ViewUpdate();

  virtual Kind kind() const = 0;

  /// \brief Validate against base metadata, which may be incomplete for creation.
  /// \return Success or kValidationFailed for an invalid update.
  virtual Status Validate(const ViewMetadata& base) const = 0;

  virtual bool Equals(const ViewUpdate& other) const = 0;

  /// \brief Copy this update. Immutable schemas may be shared between copies.
  virtual std::unique_ptr<ViewUpdate> Clone() const = 0;

  friend bool operator==(const ViewUpdate& lhs, const ViewUpdate& rhs) {
    return lhs.Equals(rhs);
  }
};

namespace view {

/// \brief Assign a UUID to a view that does not yet have one.
class ICEBERG_EXPORT AssignUUID : public ViewUpdate {
 public:
  explicit AssignUUID(std::string uuid) : uuid_(std::move(uuid)) {}

  const std::string& uuid() const { return uuid_; }

  Kind kind() const override { return Kind::kAssignUUID; }

  Status Validate(const ViewMetadata& base) const override;

  bool Equals(const ViewUpdate& other) const override;

  std::unique_ptr<ViewUpdate> Clone() const override;

 private:
  std::string uuid_;
};

/// \brief Upgrade the view format version.
class ICEBERG_EXPORT UpgradeFormatVersion : public ViewUpdate {
 public:
  explicit UpgradeFormatVersion(int8_t format_version)
      : format_version_(format_version) {}

  int8_t format_version() const { return format_version_; }

  Kind kind() const override { return Kind::kUpgradeFormatVersion; }

  Status Validate(const ViewMetadata& base) const override;

  bool Equals(const ViewUpdate& other) const override;

  std::unique_ptr<ViewUpdate> Clone() const override;

 private:
  int8_t format_version_;
};

/// \brief Add a schema, permitting an existing ID only for identical content.
class ICEBERG_EXPORT AddSchema : public ViewUpdate {
 public:
  explicit AddSchema(std::shared_ptr<Schema> schema) : schema_(std::move(schema)) {}

  const std::shared_ptr<Schema>& schema() const { return schema_; }

  Kind kind() const override { return Kind::kAddSchema; }

  Status Validate(const ViewMetadata& base) const override;

  bool Equals(const ViewUpdate& other) const override;

  std::unique_ptr<ViewUpdate> Clone() const override;

 private:
  std::shared_ptr<Schema> schema_;
};

/// \brief Set the base location for newly written view metadata.
class ICEBERG_EXPORT SetLocation : public ViewUpdate {
 public:
  explicit SetLocation(std::string location) : location_(std::move(location)) {}

  const std::string& location() const { return location_; }

  Kind kind() const override { return Kind::kSetLocation; }

  Status Validate(const ViewMetadata& base) const override;

  bool Equals(const ViewUpdate& other) const override;

  std::unique_ptr<ViewUpdate> Clone() const override;

 private:
  std::string location_;
};

/// \brief Set string-valued properties, retaining unmodified keys.
class ICEBERG_EXPORT SetProperties : public ViewUpdate {
 public:
  explicit SetProperties(std::unordered_map<std::string, std::string> updated)
      : updated_(std::move(updated)) {}

  const std::unordered_map<std::string, std::string>& updated() const { return updated_; }

  Kind kind() const override { return Kind::kSetProperties; }

  Status Validate(const ViewMetadata& base) const override;

  bool Equals(const ViewUpdate& other) const override;

  std::unique_ptr<ViewUpdate> Clone() const override;

 private:
  std::unordered_map<std::string, std::string> updated_;
};

/// \brief Remove properties that exist in the base metadata.
class ICEBERG_EXPORT RemoveProperties : public ViewUpdate {
 public:
  explicit RemoveProperties(std::unordered_set<std::string> removed)
      : removed_(std::move(removed)) {}

  const std::unordered_set<std::string>& removed() const { return removed_; }

  Kind kind() const override { return Kind::kRemoveProperties; }

  Status Validate(const ViewMetadata& base) const override;

  bool Equals(const ViewUpdate& other) const override;

  std::unique_ptr<ViewUpdate> Clone() const override;

 private:
  std::unordered_set<std::string> removed_;
};

/// \brief Add a version, validating its definition and schema reference.
class ICEBERG_EXPORT AddViewVersion : public ViewUpdate {
 public:
  explicit AddViewVersion(std::shared_ptr<ViewVersion> view_version)
      : view_version_(std::move(view_version)) {}

  const std::shared_ptr<ViewVersion>& view_version() const { return view_version_; }

  Kind kind() const override { return Kind::kAddViewVersion; }

  Status Validate(const ViewMetadata& base) const override;

  bool Equals(const ViewUpdate& other) const override;

  std::unique_ptr<ViewUpdate> Clone() const override;

 private:
  std::shared_ptr<ViewVersion> view_version_;
};

/// \brief Select an existing version or the last version added in this commit.
class ICEBERG_EXPORT SetCurrentViewVersion : public ViewUpdate {
 public:
  explicit SetCurrentViewVersion(int32_t view_version_id)
      : view_version_id_(view_version_id) {}

  int32_t view_version_id() const { return view_version_id_; }

  Kind kind() const override { return Kind::kSetCurrentViewVersion; }

  Status Validate(const ViewMetadata& base) const override;

  bool Equals(const ViewUpdate& other) const override;

  std::unique_ptr<ViewUpdate> Clone() const override;

 private:
  int32_t view_version_id_;
};

}  // namespace view
}  // namespace iceberg
