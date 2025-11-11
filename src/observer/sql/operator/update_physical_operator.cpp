/* Copyright (c) 2021 OceanBase and/or its affiliates. All rights reserved.
miniob is licensed under Mulan PSL v2.
You can use this software according to the terms and conditions of the Mulan PSL v2.
You may obtain a copy of Mulan PSL v2 at:
        http://license.coscl.org.cn/MulanPSL2
THIS SOFTWARE IS PROVIDED ON AN "AS IS" BASIS, WITHOUT WARRANTIES OF ANY KIND,
EITHER EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO NON-INFRINGEMENT,
MERCHANTABILITY OR FIT FOR A PARTICULAR PURPOSE.
See the Mulan PSL v2 for more details. */

#include "sql/operator/update_physical_operator.h"
#include "common/log/log.h"
#include "sql/expr/tuple.h"
#include "storage/table/table.h"
#include "storage/trx/trx.h"

RC UpdatePhysicalOperator::open(Trx *trx)
{
  if (children_.empty()) {
    return RC::SUCCESS;
  }

  unique_ptr<PhysicalOperator> &child = children_[0];

  RC rc = child->open(trx);
  if (OB_FAIL(rc)) {
    LOG_WARN("failed to open child operator: %s", strrc(rc));
    return rc;
  }

  trx_ = trx;

  while (OB_SUCC(rc = child->next())) {
    Tuple *tuple = child->current_tuple();
    if (nullptr == tuple) {
      LOG_WARN("failed to get current record: %s", strrc(rc));
      return rc;
    }
    RowTuple *row_tuple = static_cast<RowTuple *>(tuple);
    Record   &record    = row_tuple->record();
    records_.emplace_back(std::move(record));
  }
  child->close();

  // 批量执行更新（delete + insert）
  const int offset = field_meta_->offset();
  const int len    = field_meta_->len();

  for (Record &old_record : records_) {
    Record new_record;
    RC rc_new = new_record.copy_data(old_record.data(), old_record.len());
    if (OB_FAIL(rc_new)) {
      LOG_WARN("failed to copy record data. rc=%s", strrc(rc_new));
      return rc_new;
    }
    // 构造字段内容到临时缓冲，避免非 CHARS 类型 data() 为 nullptr
    std::vector<char> tmp(len, 0);
    switch (field_meta_->type()) {
      case AttrType::INTS: {
        int v = value_.get_int();
        memcpy(tmp.data(), &v, std::min<int>(len, sizeof(int)));
      } break;
      case AttrType::FLOATS: {
        float f = value_.get_float();
        memcpy(tmp.data(), &f, std::min<int>(len, sizeof(float)));
      } break;
      case AttrType::BOOLEANS: {
        bool b = value_.get_boolean();
        memcpy(tmp.data(), &b, std::min<int>(len, (int)sizeof(bool)));
      } break;
      case AttrType::DATES: {
        int dv = value_.get_int(); // 日期内部以 int 存储
        memcpy(tmp.data(), &dv, std::min<int>(len, (int)sizeof(int)));
      } break;
      case AttrType::CHARS: {
        std::string s = value_.get_string();
        if (!s.empty()) {
          memcpy(tmp.data(), s.data(), std::min<int>(s.size(), len));
        }
      } break;
      default: {
        // 未知类型，保持全零，交由下层校验
      } break;
    }
    rc_new = new_record.set_field(offset, len, tmp.data());
    if (OB_FAIL(rc_new)) {
      LOG_WARN("failed to set field for updated record. rc=%s", strrc(rc_new));
      return rc_new;
    }

    RC rc_upd = trx_->update_record(table_, old_record, new_record);
    if (rc_upd == RC::RECORD_INVISIBLE) {
      // 跳过对当前事务不可见的记录
      continue;
    }
    if (OB_FAIL(rc_upd)) {
      LOG_WARN("failed to update record. rc=%s", strrc(rc_upd));
      return rc_upd;
    }
  }
  return RC::SUCCESS;
}


