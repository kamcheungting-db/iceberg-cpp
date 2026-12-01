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

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

#include <gtest/gtest.h>

#include "iceberg/schema.h"
#include "iceberg/schema_field.h"
#include "iceberg/test/matchers.h"
#include "iceberg/type.h"
#include "iceberg/util/checked_cast.h"
#include "iceberg/view/view_metadata.h"
#include "iceberg/view/view_version.h"

namespace iceberg {
namespace {

constexpr std::string_view kUuid = "fa6506c3-7681-40c8-86dc-e36561f83385";

std::shared_ptr<Schema> MakeUpdateSchema(int32_t id = 0) {
  return std::make_shared<Schema>(
      std::vector<SchemaField>{SchemaField::MakeRequired(1, "id", int64(), "identifier")},
      id);
}

std::shared_ptr<ViewVersion> MakeUpdateVersion(int32_t id = 1, int32_t schema_id = 0) {
  return std::make_shared<ViewVersion>(ViewVersion{
      .version_id = id,
      .schema_id = schema_id,
      .representations = {SqlViewRepresentation{.sql = "SELECT id FROM events",
                                                .dialect = "spark"}},
  });
}

ViewMetadata MakeUpdateBase() {
  return ViewMetadata{
      .view_uuid = std::string(kUuid),
      .location = "s3://bucket/view",
      .schemas = {MakeUpdateSchema()},
      .current_version_id = 1,
      .versions = {MakeUpdateVersion()},
      .properties = {{"comment", "events"}, {"old", "value"}},
  };
}

std::vector<std::unique_ptr<ViewUpdate>> MakeUpdates() {
  std::vector<std::unique_ptr<ViewUpdate>> updates;
  updates.push_back(std::make_unique<view::AssignUUID>(std::string(kUuid)));
  updates.push_back(std::make_unique<view::UpgradeFormatVersion>(1));
  updates.push_back(std::make_unique<view::AddSchema>(MakeUpdateSchema()));
  updates.push_back(std::make_unique<view::SetLocation>("s3://bucket/updated"));
  updates.push_back(std::make_unique<view::SetProperties>(
      std::unordered_map<std::string, std::string>{{"comment", "updated"}}));
  updates.push_back(
      std::make_unique<view::RemoveProperties>(std::unordered_set<std::string>{"old"}));
  updates.push_back(std::make_unique<view::AddViewVersion>(MakeUpdateVersion(2)));
  updates.push_back(std::make_unique<view::SetCurrentViewVersion>(1));
  return updates;
}

TEST(ViewUpdateTest, AssignUuidValidatesNewIdentity) {
  ViewMetadata empty;
  const view::AssignUUID update{std::string(kUuid)};
  EXPECT_THAT(update.Validate(empty), IsOk());
  EXPECT_EQ(update.uuid(), kUuid);
  EXPECT_TRUE(empty.view_uuid.empty());
  EXPECT_THAT(view::AssignUUID("FA6506C3-7681-40C8-86DC-E36561F83385").Validate(empty),
              IsOk());
  for (const auto* uuid : {"", "x", "fa6506c3-7681-40c8-86dc"}) {
    SCOPED_TRACE(uuid);
    EXPECT_THAT(view::AssignUUID(uuid).Validate(empty),
                IsError(ErrorKind::kValidationFailed));
  }
}

TEST(ViewUpdateTest, AssignUuidRejectsAnExistingIdentityEvenWhenEqual) {
  const auto base = MakeUpdateBase();
  EXPECT_THAT(view::AssignUUID(std::string(kUuid)).Validate(base),
              IsError(ErrorKind::kValidationFailed));
  EXPECT_THAT(view::AssignUUID("fa6506c3-7681-40c8-86dc-e36561f83386").Validate(base),
              IsError(ErrorKind::kValidationFailed));
}

TEST(ViewUpdateTest, UpgradeAllowsOnlySupportedVersionAndRejectsDowngrade) {
  auto base = MakeUpdateBase();
  const view::UpgradeFormatVersion update(1);
  EXPECT_EQ(update.format_version(), 1);
  EXPECT_THAT(update.Validate(base), IsOk());
  for (const int8_t format_version : {-1, 0, 2}) {
    EXPECT_THAT(view::UpgradeFormatVersion(format_version).Validate(base),
                IsError(ErrorKind::kValidationFailed));
  }
  base.format_version = 2;
  EXPECT_THAT(update.Validate(base), IsError(ErrorKind::kValidationFailed));
}

TEST(ViewUpdateTest, AddSchemaAcceptsNewAndIdenticalSchemas) {
  const auto base = MakeUpdateBase();
  const view::AddSchema same(MakeUpdateSchema());
  EXPECT_THAT(same.Validate(base), IsOk());
  EXPECT_EQ(same.schema()->schema_id(), 0);
  EXPECT_THAT(view::AddSchema(MakeUpdateSchema(1)).Validate(base), IsOk());
  EXPECT_THAT(view::AddSchema(MakeUpdateSchema()).Validate(ViewMetadata{}), IsOk());
}

TEST(ViewUpdateTest, AddSchemaRejectsIdCollisionIncludingCommentChanges) {
  auto base = MakeUpdateBase();
  const auto fields = base.schemas[0]->fields();
  for (const auto& field :
       {fields[0].WithName("renamed"), fields[0].WithType(string()),
        fields[0].WithDoc("updated comment"), fields[0].AsOptional()}) {
    const auto changed = std::make_shared<Schema>(std::vector<SchemaField>{field}, 0);
    EXPECT_THAT(view::AddSchema(changed).Validate(base),
                IsError(ErrorKind::kValidationFailed));
  }
}

TEST(ViewUpdateTest, AddSchemaComparesNestedCommentsAndIdentifierFields) {
  auto base = MakeUpdateBase();
  const auto nested_schema = [](std::string_view doc) {
    return std::make_shared<Schema>(std::vector<SchemaField>{SchemaField::MakeOptional(
        1, "nested",
        std::make_shared<StructType>(std::vector<SchemaField>{
            SchemaField::MakeOptional(2, "value", string(), doc)}))});
  };
  base.schemas = {nested_schema("original")};
  EXPECT_THAT(view::AddSchema(nested_schema("original")).Validate(base), IsOk());
  EXPECT_THAT(view::AddSchema(nested_schema("changed")).Validate(base),
              IsError(ErrorKind::kValidationFailed));

  base = MakeUpdateBase();
  ICEBERG_UNWRAP_OR_FAIL(
      auto with_identifier,
      Schema::Make(std::vector<SchemaField>{base.schemas[0]->fields()[0]}, 0,
                   std::vector<int32_t>{1}));
  EXPECT_THAT(view::AddSchema(std::move(with_identifier)).Validate(base),
              IsError(ErrorKind::kValidationFailed));
}

TEST(ViewUpdateTest, AddSchemaRejectsNullAndNegativeIds) {
  const auto base = MakeUpdateBase();
  EXPECT_THAT(view::AddSchema(nullptr).Validate(base),
              IsError(ErrorKind::kValidationFailed));
  EXPECT_THAT(view::AddSchema(MakeUpdateSchema(-1)).Validate(base),
              IsError(ErrorKind::kValidationFailed));
}

TEST(ViewUpdateTest, AddSchemaUsesViewStructureRules) {
  const auto base = MakeUpdateBase();
  const std::vector<std::vector<SchemaField>> invalid_fields{
      {SchemaField::MakeOptional(1, "a", int32()),
       SchemaField::MakeOptional(1, "b", int32())},
      {SchemaField::MakeOptional(1, "a", int32()),
       SchemaField::MakeOptional(2, "a", int32())},
      {SchemaField::MakeRequired(1, "a", unknown())},
      {SchemaField::MakeOptional(1, "a", nullptr)},
      {SchemaField::MakeOptional(1, "a",
                                 std::make_shared<StructType>(std::vector<SchemaField>{
                                     SchemaField::MakeOptional(1, "b", int32())}))}};
  for (const auto& fields : invalid_fields) {
    EXPECT_THAT(view::AddSchema(std::make_shared<Schema>(fields, 2)).Validate(base),
                IsError(ErrorKind::kValidationFailed));
  }
  auto schema = std::make_shared<Schema>(
      std::vector<SchemaField>{SchemaField::MakeOptional(1, "unknown", unknown()),
                               SchemaField::MakeOptional(2, "ts", timestamp_ns())},
      2);
  EXPECT_THAT(view::AddSchema(schema).Validate(base), IsOk());
}

TEST(ViewUpdateTest, SetLocationRequiresNonEmptyLocation) {
  const auto base = MakeUpdateBase();
  const view::SetLocation update("s3://bucket/updated");
  EXPECT_THAT(update.Validate(base), IsOk());
  EXPECT_EQ(update.location(), "s3://bucket/updated");
  EXPECT_THAT(view::SetLocation("").Validate(base),
              IsError(ErrorKind::kValidationFailed));
}

TEST(ViewUpdateTest, PropertyUpdatesAcceptEmptyAndKnownKeys) {
  const auto base = MakeUpdateBase();
  const view::SetProperties update({{"comment", "updated"}, {"custom", "value"}});
  EXPECT_THAT(update.Validate(base), IsOk());
  EXPECT_EQ(update.updated().at("comment"), "updated");
  EXPECT_THAT(view::SetProperties({}).Validate(base), IsOk());
  EXPECT_THAT(view::RemoveProperties({}).Validate(base), IsOk());
  const view::RemoveProperties remove({"old"});
  EXPECT_THAT(remove.Validate(base), IsOk());
  EXPECT_TRUE(remove.removed().contains("old"));
}

TEST(ViewUpdateTest, RemovePropertiesRejectsMissingKeysWithoutRemovingAnything) {
  const auto base = MakeUpdateBase();
  const view::RemoveProperties update({"old", "missing"});
  EXPECT_THAT(update.Validate(base), IsError(ErrorKind::kValidationFailed));
  EXPECT_EQ(base.properties.at("old"), "value");
}

TEST(ViewUpdateTest, AddVersionAcceptsKnownSchemaAndIdenticalVersion) {
  const auto base = MakeUpdateBase();
  const view::AddViewVersion update(MakeUpdateVersion(2));
  EXPECT_THAT(update.Validate(base), IsOk());
  EXPECT_EQ(update.view_version()->version_id, 2);
  EXPECT_THAT(view::AddViewVersion(MakeUpdateVersion()).Validate(base), IsOk());
}

TEST(ViewUpdateTest, AddVersionRejectsNullNegativeIdsAndUnknownSchema) {
  const auto base = MakeUpdateBase();
  EXPECT_THAT(view::AddViewVersion(nullptr).Validate(base),
              IsError(ErrorKind::kValidationFailed));
  for (const auto& version :
       {MakeUpdateVersion(-1), MakeUpdateVersion(2, -2), MakeUpdateVersion(2, 99)}) {
    EXPECT_THAT(view::AddViewVersion(version).Validate(base),
                IsError(ErrorKind::kValidationFailed));
  }
}

TEST(ViewUpdateTest, AddVersionDefersLastAddedSchemaResolution) {
  const auto version = MakeUpdateVersion(2, ViewUpdate::kLastAddedId);
  const view::AddViewVersion update(version);
  EXPECT_THAT(update.Validate(ViewMetadata{}), IsOk());
  EXPECT_EQ(update.view_version()->schema_id, ViewUpdate::kLastAddedId);
  const auto base = MakeUpdateBase();
  version->version_id = base.current_version_id;
  EXPECT_THAT(update.Validate(base), IsOk());
  EXPECT_EQ(version->schema_id, ViewUpdate::kLastAddedId);
}

TEST(ViewUpdateTest, AddVersionRejectsIdCollisionWithDifferentContent) {
  const auto base = MakeUpdateBase();
  auto changed = MakeUpdateVersion();
  changed->summary["engine-name"] = "new engine";
  EXPECT_THAT(view::AddViewVersion(changed).Validate(base),
              IsError(ErrorKind::kValidationFailed));
}

TEST(ViewUpdateTest, AddVersionRejectsCaseInsensitiveDuplicateDialects) {
  const auto base = MakeUpdateBase();
  for (const auto& pair : {std::pair{"spark", "SPARK"}, std::pair{"Éngine", "éngine"}}) {
    auto version = MakeUpdateVersion(2);
    version->representations = {
        SqlViewRepresentation{.sql = "SELECT 1", .dialect = pair.first},
        SqlViewRepresentation{.sql = "SELECT 2", .dialect = pair.second}};
    EXPECT_THAT(view::AddViewVersion(version).Validate(base),
                IsError(ErrorKind::kValidationFailed));
    version->schema_id = ViewUpdate::kLastAddedId;
    EXPECT_THAT(view::AddViewVersion(version).Validate(ViewMetadata{}),
                IsError(ErrorKind::kValidationFailed));
  }
}

TEST(ViewUpdateTest, AddVersionChecksRepresentationFields) {
  const auto base = MakeUpdateBase();
  const std::vector<ViewRepresentation> invalid{
      SqlViewRepresentation{.sql = "", .dialect = "spark"},
      SqlViewRepresentation{.sql = "SELECT 1", .dialect = ""},
      UnknownViewRepresentation{.type = ""},
      UnknownViewRepresentation{.type = "sql"},
      UnknownViewRepresentation{.type = "SQL"},
      UnknownViewRepresentation{.type = "SqL"},
      UnknownViewRepresentation{.type = "future", .extra_fields = {{"type", "sql"}}}};
  for (const auto& representation : invalid) {
    auto version = MakeUpdateVersion(2);
    version->representations = {representation};
    EXPECT_THAT(view::AddViewVersion(version).Validate(base),
                IsError(ErrorKind::kValidationFailed));
  }
}

TEST(ViewUpdateTest, AddVersionAcceptsDistinctDialectsAndPreservesOpaquePayloads) {
  const auto base = MakeUpdateBase();
  auto version = MakeUpdateVersion(2);
  const UnknownViewRepresentation opaque{
      .type = "future", .extra_fields = {{"payload", {{"nested", {1, "query"}}}}}};
  version->representations.emplace_back(
      SqlViewRepresentation{.sql = "SELECT 1", .dialect = "trino"});
  version->representations.emplace_back(opaque);
  const view::AddViewVersion update(version);
  EXPECT_THAT(update.Validate(base), IsOk());
  const auto copy = update.Clone();
  EXPECT_EQ(update, *copy);
  EXPECT_EQ(std::get<UnknownViewRepresentation>(version->representations.back()), opaque);
}

TEST(ViewUpdateTest, SetCurrentVersionValidatesReferencesAndDefersLastAdded) {
  const auto base = MakeUpdateBase();
  const view::SetCurrentViewVersion update(1);
  EXPECT_THAT(update.Validate(base), IsOk());
  EXPECT_EQ(update.view_version_id(), 1);
  EXPECT_THAT(
      view::SetCurrentViewVersion(ViewUpdate::kLastAddedId).Validate(ViewMetadata{}),
      IsOk());
  for (const int32_t id : {-2, 0, 99}) {
    EXPECT_THAT(view::SetCurrentViewVersion(id).Validate(base),
                IsError(ErrorKind::kValidationFailed));
  }
}

TEST(ViewUpdateTest, UpdatesDoNotRevalidateUnrelatedLegacyValues) {
  auto base = MakeUpdateBase();
  base.current_version_id = 99;
  base.versions[0]->representations.push_back(base.versions[0]->representations[0]);
  EXPECT_THAT(base.Validate(), IsError(ErrorKind::kValidationFailed));
  EXPECT_THAT(view::SetProperties({{"comment", "repaired"}}).Validate(base), IsOk());
  EXPECT_THAT(view::RemoveProperties({"old"}).Validate(base), IsOk());
  EXPECT_THAT(view::SetLocation("s3://bucket/new").Validate(base), IsOk());
  EXPECT_THAT(view::SetCurrentViewVersion(1).Validate(base), IsOk());
  EXPECT_THAT(view::AddSchema(MakeUpdateSchema(2)).Validate(base), IsOk());
  EXPECT_THAT(view::AddViewVersion(MakeUpdateVersion(2)).Validate(base), IsOk());
}

TEST(ViewUpdateTest, ValidatingUpdatesDoesNotModifyTheBase) {
  const auto base = MakeUpdateBase();
  const auto before = MakeUpdateBase();
  const auto updates = MakeUpdates();
  for (const auto& update : updates) {
    const auto before_update = update->Clone();
    static_cast<void>(update->Validate(base));
    EXPECT_EQ(base, before);
    EXPECT_EQ(*update, *before_update);
  }
}

TEST(ViewUpdateTest, KindsEqualityAndCloningDispatchThroughTheBaseClass) {
  const auto updates = MakeUpdates();
  const std::vector<ViewUpdate::Kind> expected{
      ViewUpdate::Kind::kAssignUUID,     ViewUpdate::Kind::kUpgradeFormatVersion,
      ViewUpdate::Kind::kAddSchema,      ViewUpdate::Kind::kSetLocation,
      ViewUpdate::Kind::kSetProperties,  ViewUpdate::Kind::kRemoveProperties,
      ViewUpdate::Kind::kAddViewVersion, ViewUpdate::Kind::kSetCurrentViewVersion};
  ASSERT_EQ(updates.size(), expected.size());
  for (size_t i = 0; i < updates.size(); ++i) {
    const auto& update = updates[i];
    EXPECT_EQ(update->kind(), expected[i]);
    const auto copy = update->Clone();
    EXPECT_NE(update.get(), copy.get());
    EXPECT_EQ(copy->kind(), update->kind());
    EXPECT_EQ(*copy, *update);
    for (size_t j = 0; j < updates.size(); ++j) {
      EXPECT_EQ(update->Equals(*updates[j]), i == j);
    }
  }
}

TEST(ViewUpdateTest, EqualityComparesPayloadsByValue) {
  EXPECT_NE(view::AssignUUID("one"), view::AssignUUID("two"));
  EXPECT_NE(view::UpgradeFormatVersion(1), view::UpgradeFormatVersion(2));
  EXPECT_NE(view::SetLocation("one"), view::SetLocation("two"));
  EXPECT_NE(view::SetCurrentViewVersion(1), view::SetCurrentViewVersion(2));
  EXPECT_EQ(view::AddSchema(MakeUpdateSchema()), view::AddSchema(MakeUpdateSchema()));
  EXPECT_NE(view::AddSchema(MakeUpdateSchema()), view::AddSchema(MakeUpdateSchema(2)));
  EXPECT_EQ(view::AddViewVersion(MakeUpdateVersion()),
            view::AddViewVersion(MakeUpdateVersion()));
  EXPECT_NE(view::AddViewVersion(MakeUpdateVersion()),
            view::AddViewVersion(MakeUpdateVersion(2)));
  EXPECT_EQ(view::SetProperties({{"one", "1"}, {"two", "2"}}),
            view::SetProperties({{"two", "2"}, {"one", "1"}}));
  EXPECT_NE(view::SetProperties({{"one", "1"}}), view::SetProperties({{"one", "2"}}));
  EXPECT_EQ(view::RemoveProperties({"one", "two"}),
            view::RemoveProperties({"two", "one"}));
  EXPECT_NE(view::RemoveProperties({"one"}), view::RemoveProperties({"two"}));
}

TEST(ViewUpdateTest, NullPayloadsCanBeComparedAndCloned) {
  const view::AddSchema null_schema(nullptr);
  EXPECT_EQ(null_schema, view::AddSchema(nullptr));
  EXPECT_NE(null_schema, view::AddSchema(MakeUpdateSchema()));
  EXPECT_NE(view::AddSchema(MakeUpdateSchema()), null_schema);
  EXPECT_EQ(null_schema, *null_schema.Clone());
  const view::AddViewVersion null_version(nullptr);
  EXPECT_EQ(null_version, view::AddViewVersion(nullptr));
  EXPECT_NE(null_version, view::AddViewVersion(MakeUpdateVersion()));
  EXPECT_NE(view::AddViewVersion(MakeUpdateVersion()), null_version);
  EXPECT_EQ(null_version, *null_version.Clone());
}

TEST(ViewUpdateTest, ClonedVersionRetainsItsOwnDefinition) {
  auto version = MakeUpdateVersion(2);
  const view::AddViewVersion update(version);
  const auto copy = update.Clone();
  const auto& copied_version =
      internal::checked_cast<const view::AddViewVersion&>(*copy).view_version();
  EXPECT_NE(copied_version.get(), version.get());
  version->summary["engine-name"] = "changed";
  std::get<SqlViewRepresentation>(version->representations[0]).sql = "SELECT 2";
  EXPECT_TRUE(copied_version->summary.empty());
  EXPECT_EQ(GetSql(copied_version->representations[0])->sql, "SELECT id FROM events");
  EXPECT_NE(update, *copy);
}

}  // namespace
}  // namespace iceberg
