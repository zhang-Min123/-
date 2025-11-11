/* Copyright (c) 2021 OceanBase and/or its affiliates. All rights reserved.
miniob is licensed under Mulan PSL v2.
You can use this software according to the terms and conditions of the Mulan PSL v2.
You may obtain a copy of Mulan PSL v2 at:
         http://license.coscl.org.cn/MulanPSL2
THIS SOFTWARE IS PROVIDED ON AN "AS IS" BASIS, WITHOUT WARRANTIES OF ANY KIND,
EITHER EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO NON-INFRINGEMENT,
MERCHANTABILITY OR FIT FOR A PARTICULAR PURPOSE.
See the Mulan PSL v2 for more details. */

//
// Created by Wangyunlai on 2022/5/22.
//

#include "sql/stmt/update_stmt.h"
#include "common/log/log.h"
#include "sql/stmt/filter_stmt.h"
#include "storage/db/db.h"
#include "storage/table/table.h"
#include "storage/table/table_meta.h"
#include "common/value.h"

RC UpdateStmt::create(Db *db, const UpdateSqlNode &update, Stmt *&stmt)
{
  stmt = nullptr;
  if (db == nullptr) {
    LOG_WARN("invalid argument. db is null");
    return RC::INVALID_ARGUMENT;
  }

  const char *table_name = update.relation_name.c_str();
  if (table_name == nullptr || table_name[0] == '\0') {
    LOG_WARN("invalid table name");
    return RC::INVALID_ARGUMENT;
  }

  Table *table = db->find_table(table_name);
  if (nullptr == table) {
    LOG_WARN("no such table. db=%s, table_name=%s", db->name(), table_name);
    return RC::SCHEMA_TABLE_NOT_EXIST;
  }

  const char *attr_name = update.attribute_name.c_str();
  const TableMeta &table_meta = table->table_meta();
  const FieldMeta *field_meta = table_meta.field(attr_name);
  if (field_meta == nullptr || !field_meta->visible()) {
    LOG_WARN("no such field in table. table=%s, field=%s", table_name, attr_name);
    return RC::SCHEMA_FIELD_NOT_EXIST;
  }

  // 类型检查/必要时转换
  Value val = update.value;
  if (val.attr_type() == AttrType::UNDEFINED) {
    LOG_WARN("invalid value type");
    return RC::INVALID_ARGUMENT;
  }
  if (val.attr_type() != field_meta->type()) {
    Value casted;
    RC rc = Value::cast_to(val, field_meta->type(), casted);
    if (OB_FAIL(rc)) {
      LOG_WARN("failed to cast value from %d to %d", val.attr_type(), field_meta->type());
      return rc;
    }
    val = casted;
  }
  // CHARS 长度处理延后到物理算子中统一完成，避免悬空内存

  // 构建 FilterStmt（WHERE）
  unordered_map<string, Table *> table_map;
  table_map.emplace(table_name, table);
  FilterStmt *filter_stmt = nullptr;
  RC rc = FilterStmt::create(
      db, table, &table_map, update.conditions.data(), static_cast<int>(update.conditions.size()), filter_stmt);
  if (OB_FAIL(rc)) {
    LOG_WARN("failed to create filter statement for update. rc=%s", strrc(rc));
    return rc;
  }

  stmt = new UpdateStmt(table, attr_name, val, filter_stmt);
  return RC::SUCCESS;
}
