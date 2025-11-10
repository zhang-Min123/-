#include "common/lang/comparator.h"
#include "common/log/log.h"
#include "common/type/date_type.h"
#include "common/value.h"
#include <cstdio>

int DateType::compare(const Value &left, const Value &right) const {
  ASSERT(left.attr_type() == AttrType::DATES, "left type is not date");
  ASSERT(right.attr_type() == AttrType::DATES || right.attr_type() == AttrType::CHARS, "right type is not date or string");

  int left_val = left.get_int_value();
  int right_val;

  if (right.attr_type() == AttrType::DATES) {
    right_val = right.get_int_value();
  } else if (right.attr_type() == AttrType::CHARS) {
    // 把字符串转成 date 值（相当于 set_value_from_str）
    Value tmp;
    RC rc = set_value_from_str(tmp, right.get_string());
    if (rc != RC::SUCCESS) {
      LOG_WARN("invalid date string for compare: %s", right.get_string().c_str());
      return 0; // 无法比较，返回相等避免崩溃
    }
    right_val = tmp.get_int_value();
  } else {
    LOG_WARN("unsupported type compare in DateType");
    return 0;
  }

  return (left_val > right_val) - (left_val < right_val);
}


RC DateType::max(const Value &left, const Value &right, Value &result) const
{
    int left_val  = left.get_int_value();
    int right_val = right.get_int_value();
    if (left_val > right_val) {
        result.set_int_value(left_val);
    } else {
        result.set_int_value(right_val);
    }
    return RC::SUCCESS;
}

RC DateType::min(const Value &left, const Value &right, Value &result) const
{
    int left_val  = left.get_int_value();
    int right_val = right.get_int_value();
    if (left_val < right_val) {
        result.set_int_value(left_val);
    } else {
        result.set_int_value(right_val);
    }
    return RC::SUCCESS;
}


RC DateType::set_value_from_str(Value &val, const std::string &data) const
{
    int year = 0, month = 0, day = 0;
    
    // 核心修复：使用 sscanf 自动解析 YYYY-M-D, YYYY-MM-DD 等格式
    if (sscanf(data.c_str(), "%d-%d-%d", &year, &month, &day) != 3) {
        LOG_WARN("Failed to parse date string: %s. Expected format YYYY-MM-DD", data.c_str());
        return RC::INVALID_ARGUMENT;
    }

    // 基本的范围和边界检查 (保留你的原逻辑，但简化了)
    if (year < 0 || month < 1 || month > 12 || day < 1) {
        return RC::RANGE_ERROR;
    }

    // 闰年和每月天数检查
    int days_in_month[] = {0, 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    if ((year % 4 == 0 && year % 100 != 0) || (year % 400 == 0)) {
        days_in_month[2] = 29;
    }

    if (day > days_in_month[month]) {
        LOG_WARN("Day value %d exceeds the maximum for month %d in year %d", day, month, year);
        return RC::RANGE_ERROR;
    }

    // 编码为 YYYYMMDD 整数格式存储
    int encoded = year * 10000 + month * 100 + day;
    val.set_int_value(encoded);

    return RC::SUCCESS;
}




RC DateType::cast_to(const Value &val, AttrType type, Value &result) const
{
  // 日期类型不支持转换
  switch (type) {
    default: return RC::UNIMPLEMENTED;
  }
  return RC::SUCCESS;
}

int DateType::cast_cost(AttrType type)
{
  if (type == AttrType::DATES) {
    return 0;
  }
  return INT32_MAX;
}

// 将 YYYYMMDD 格式的时间转换为 YYYY-MM-DD 格式
RC DateType::to_string(const Value &val, std::string &result) const
{
    int date = val.get_int_value();
    int year  = date / 10000;
    int month = (date / 100) % 100;
    int day   = date % 100;

    if (month < 1 || month > 12) return RC::RANGE_ERROR;

    int days_in_month[] = {0,31,28,31,30,31,30,31,31,30,31,30,31};
    if ((year % 4 == 0 && year % 100 != 0) || (year % 400 == 0)) {
        days_in_month[2] = 29;
    }
    if (day < 1 || day > days_in_month[month]) return RC::RANGE_ERROR;

    result = std::to_string(year) + "-" +
             (month < 10 ? "0" : "") + std::to_string(month) + "-" +
             (day < 10 ? "0" : "") + std::to_string(day);

    return RC::SUCCESS;
}