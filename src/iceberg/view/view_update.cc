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

#include "iceberg/view/view_update.h"

#include <memory>

#include "iceberg/schema.h"
#include "iceberg/util/checked_cast.h"
#include "iceberg/util/macros.h"
#include "iceberg/util/uuid.h"
#include "iceberg/view/view_metadata.h"
#include "iceberg/view/view_metadata_internal.h"
#include "iceberg/view/view_version.h"

namespace iceberg {

ViewUpdate::~ViewUpdate() = default;

namespace view {

Status AssignUUID::Validate(const ViewMetadata& base) const {
  if (!base.view_uuid.empty()) {
    return ValidationFailed("Cannot assign a UUID to a view that already has one");
  }
  if (auto uuid = Uuid::FromString(uuid_); !uuid.has_value()) {
    return ValidationFailed("Invalid view UUID '{}': {}", uuid_, uuid.error().message);
  }
  return {};
}

Status UpgradeFormatVersion::Validate(const ViewMetadata& base) const {
  if (format_version_ != ViewMetadata::kSupportedViewFormatVersion) {
    return ValidationFailed("Unsupported view format version: {}",
                            static_cast<int>(format_version_));
  }
  if (format_version_ < base.format_version) {
    return ValidationFailed("Cannot downgrade view format version from {} to {}",
                            static_cast<int>(base.format_version),
                            static_cast<int>(format_version_));
  }
  return {};
}

Status AddSchema::Validate(const ViewMetadata& base) const {
  if (schema_ == nullptr) {
    return ValidationFailed("Cannot add a null view schema");
  }
  if (schema_->schema_id() < 0) {
    return ValidationFailed("View schema ID must be non-negative: {}",
                            schema_->schema_id());
  }
  if (auto status = internal::ValidateViewSchema(*schema_); !status.has_value()) {
    return ValidationFailed("Invalid view schema {}: {}", schema_->schema_id(),
                            status.error().message);
  }
  if (auto existing = base.SchemaById(schema_->schema_id()); existing.has_value()) {
    if (*schema_ != **existing) {
      return ValidationFailed("View schema ID {} already has different content",
                              schema_->schema_id());
    }
  }
  return {};
}

Status SetLocation::Validate(const ViewMetadata&) const {
  if (location_.empty()) {
    return ValidationFailed("View location must not be empty");
  }
  return {};
}

Status SetProperties::Validate(const ViewMetadata&) const { return {}; }

Status RemoveProperties::Validate(const ViewMetadata& base) const {
  for (const auto& key : removed_) {
    if (!base.properties.contains(key)) {
      return ValidationFailed("Cannot remove missing view property '{}'", key);
    }
  }
  return {};
}

Status AddViewVersion::Validate(const ViewMetadata& base) const {
  if (view_version_ == nullptr) {
    return ValidationFailed("Cannot add a null view version");
  }
  if (view_version_->version_id < 0) {
    return ValidationFailed("View version ID must be non-negative: {}",
                            view_version_->version_id);
  }
  if (view_version_->schema_id < kLastAddedId) {
    return ValidationFailed("Invalid view schema ID: {}", view_version_->schema_id);
  }
  ICEBERG_RETURN_UNEXPECTED(internal::ValidateViewVersion(*view_version_));
  if (view_version_->schema_id == kLastAddedId) {
    // Schema-dependent checks run after the builder resolves the placeholder.
    return {};
  }
  if (!base.SchemaById(view_version_->schema_id).has_value()) {
    return ValidationFailed("Cannot add view version with unknown schema ID {}",
                            view_version_->schema_id);
  }
  if (auto existing = base.VersionById(view_version_->version_id); existing.has_value()) {
    if (*view_version_ != **existing) {
      return ValidationFailed("View version ID {} already has different content",
                              view_version_->version_id);
    }
  }
  return {};
}

Status SetCurrentViewVersion::Validate(const ViewMetadata& base) const {
  if (view_version_id_ == kLastAddedId) {
    return {};
  }
  if (view_version_id_ < 0 || !base.VersionById(view_version_id_).has_value()) {
    return ValidationFailed("Cannot set current view version to unknown ID {}",
                            view_version_id_);
  }
  return {};
}

bool AssignUUID::Equals(const ViewUpdate& other) const {
  if (other.kind() != Kind::kAssignUUID) {
    return false;
  }
  const auto& update = internal::checked_cast<const AssignUUID&>(other);
  return uuid_ == update.uuid_;
}

std::unique_ptr<ViewUpdate> AssignUUID::Clone() const {
  return std::make_unique<AssignUUID>(uuid_);
}

bool UpgradeFormatVersion::Equals(const ViewUpdate& other) const {
  if (other.kind() != Kind::kUpgradeFormatVersion) {
    return false;
  }
  const auto& update = internal::checked_cast<const UpgradeFormatVersion&>(other);
  return format_version_ == update.format_version_;
}

std::unique_ptr<ViewUpdate> UpgradeFormatVersion::Clone() const {
  return std::make_unique<UpgradeFormatVersion>(format_version_);
}

bool AddSchema::Equals(const ViewUpdate& other) const {
  if (other.kind() != Kind::kAddSchema) {
    return false;
  }
  const auto& update = internal::checked_cast<const AddSchema&>(other);
  if (schema_ == nullptr || update.schema_ == nullptr) {
    return schema_ == update.schema_;
  }
  return *schema_ == *update.schema_;
}

std::unique_ptr<ViewUpdate> AddSchema::Clone() const {
  return std::make_unique<AddSchema>(schema_);
}

bool SetLocation::Equals(const ViewUpdate& other) const {
  if (other.kind() != Kind::kSetLocation) {
    return false;
  }
  const auto& update = internal::checked_cast<const SetLocation&>(other);
  return location_ == update.location_;
}

std::unique_ptr<ViewUpdate> SetLocation::Clone() const {
  return std::make_unique<SetLocation>(location_);
}

bool SetProperties::Equals(const ViewUpdate& other) const {
  if (other.kind() != Kind::kSetProperties) {
    return false;
  }
  const auto& update = internal::checked_cast<const SetProperties&>(other);
  return updated_ == update.updated_;
}

std::unique_ptr<ViewUpdate> SetProperties::Clone() const {
  return std::make_unique<SetProperties>(updated_);
}

bool RemoveProperties::Equals(const ViewUpdate& other) const {
  if (other.kind() != Kind::kRemoveProperties) {
    return false;
  }
  const auto& update = internal::checked_cast<const RemoveProperties&>(other);
  return removed_ == update.removed_;
}

std::unique_ptr<ViewUpdate> RemoveProperties::Clone() const {
  return std::make_unique<RemoveProperties>(removed_);
}

bool AddViewVersion::Equals(const ViewUpdate& other) const {
  if (other.kind() != Kind::kAddViewVersion) {
    return false;
  }
  const auto& update = internal::checked_cast<const AddViewVersion&>(other);
  if (view_version_ == nullptr || update.view_version_ == nullptr) {
    return view_version_ == update.view_version_;
  }
  return *view_version_ == *update.view_version_;
}

std::unique_ptr<ViewUpdate> AddViewVersion::Clone() const {
  return std::make_unique<AddViewVersion>(
      view_version_ ? std::make_shared<ViewVersion>(*view_version_) : nullptr);
}

bool SetCurrentViewVersion::Equals(const ViewUpdate& other) const {
  if (other.kind() != Kind::kSetCurrentViewVersion) {
    return false;
  }
  const auto& update = internal::checked_cast<const SetCurrentViewVersion&>(other);
  return view_version_id_ == update.view_version_id_;
}

std::unique_ptr<ViewUpdate> SetCurrentViewVersion::Clone() const {
  return std::make_unique<SetCurrentViewVersion>(view_version_id_);
}

}  // namespace view
}  // namespace iceberg
