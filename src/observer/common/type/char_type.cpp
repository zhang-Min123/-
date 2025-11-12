/* Copyright (c) 2021 OceanBase and/or its affiliates. All rights reserved.
miniob is licensed under Mulan PSL v2.
You can use this software according to the terms and conditions of the Mulan PSL v2.
You may obtain a copy of Mulan PSL v2 at:
         http://license.coscl.org.cn/MulanPSL2
THIS SOFTWARE IS PROVIDED ON AN "AS IS" BASIS, WITHOUT WARRANTIES OF ANY KIND,
EITHER EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO NON-INFRINGEMENT,
MERCHANTABILITY OR FIT FOR A PARTICULAR PURPOSE.
See the Mulan PSL v2 for more details. */

#include "common/lang/comparator.h"
#include "common/log/log.h"
#include "common/type/char_type.h"
#include "common/type/attr_type.h"
#include "common/type/date_type.h"
#include "common/value.h"

int CharType::compare(const Value &left, const Value &right) const
{
  ASSERT(left.attr_type() == AttrType::CHARS && right.attr_type() == AttrType::CHARS, "invalid type");
  return common::compare_string(
      (void *)left.value_.pointer_value_, left.length_, (void *)right.value_.pointer_value_, right.length_);
}

RC CharType::set_value_from_str(Value &val, const string &data) const
{
  val.set_string(data.c_str());
  return RC::SUCCESS;
}

RC CharType::cast_to(const Value &val, AttrType type, Value &result) const
{
  switch (type) {
    case AttrType::DATES: 
      return DateType().set_value_from_str(result, val.value_.pointer_value_);
    case AttrType::INTS: {
      // 尝试将字符串转换为整数
      // 使用 stol 的第二个参数来检查是否完全转换
      // 如果字符串以数字开头，即使后面有非数字字符，也会转换前面的数字部分
      try {
        size_t idx = 0;
        long long_val = stol(val.value_.pointer_value_, &idx);
        // 如果没有任何字符被转换，或者第一个字符不是数字，则转换失败
        if (idx == 0) {
          LOG_WARN("failed to convert string to int. s=%s, no valid number found", val.value_.pointer_value_);
          return RC::SCHEMA_FIELD_TYPE_MISMATCH;
        }
        // 允许部分转换（如 "16a" -> 16），这是 MySQL 兼容的行为
        int int_val = (int)(long_val);
        result.set_int(int_val);
        return RC::SUCCESS;
      } catch (exception const &ex) {
        LOG_WARN("failed to convert string to int. s=%s, ex=%s", val.value_.pointer_value_, ex.what());
        return RC::SCHEMA_FIELD_TYPE_MISMATCH;
      }
    }
    case AttrType::FLOATS: {
      // 尝试将字符串转换为浮点数
      // 使用 stof 的第二个参数来检查是否完全转换
      // 如果字符串以数字开头，即使后面有非数字字符，也会转换前面的数字部分
      try {
        size_t idx = 0;
        float float_val = stof(val.value_.pointer_value_, &idx);
        // 如果没有任何字符被转换，或者第一个字符不是数字，则转换失败
        if (idx == 0) {
          LOG_WARN("failed to convert string to float. s=%s, no valid number found", val.value_.pointer_value_);
          return RC::SCHEMA_FIELD_TYPE_MISMATCH;
        }
        // 允许部分转换（如 "16.5a" -> 16.5），这是 MySQL 兼容的行为
        result.set_float(float_val);
        return RC::SUCCESS;
      } catch (exception const &ex) {
        LOG_WARN("failed to convert string to float. s=%s, ex=%s", val.value_.pointer_value_, ex.what());
        return RC::SCHEMA_FIELD_TYPE_MISMATCH;
      }
    }
    default: 
      return RC::UNIMPLEMENTED;
  }
  return RC::SUCCESS;
}

int CharType::cast_cost(AttrType type)
{
  if (type == AttrType::CHARS) {
    return 0;
  }
  if (type == AttrType::DATES) {
    return 1;
  }
  // 支持字符串到数字的转换
  if (type == AttrType::INTS || type == AttrType::FLOATS) {
    return 2;  // 设置一个合理的转换成本
  }
  return INT32_MAX;
}

RC CharType::to_string(const Value &val, string &result) const
{
  stringstream ss;
  ss << val.value_.pointer_value_;
  result = ss.str();
  return RC::SUCCESS;
}