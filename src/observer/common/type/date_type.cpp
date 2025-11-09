#include "common/lang/comparator.h"
#include "common/log/log.h"
#include "common/type/date_type.h"
#include "common/value.h"
#include <cstdio>

int DateType::compare(const Value &left, const Value &right) const
{
    int left_val  = left.get_int_value();
    int right_val = right.get_int_value();
    if (left_val < right_val) return -1;
    if (left_val > right_val) return 1;
    return 0;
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

    // 使用 sscanf 解析，它可以自动处理 '2020-01-01', '2020-1-1' 等各种情况
    // %d 会跳过前导零，并自动识别分隔符
    if (sscanf(data.c_str(), "%d-%d-%d", &year, &month, &day) != 3) {
        // 如果解析失败（比如不是用 '-' 分隔，或者缺少部分），返回参数错误
        return RC::INVALID_ARGUMENT;
    }

    // 基本的范围检查
    if (year < 0 || month < 1 || month > 12 || day < 1) {
        return RC::RANGE_ERROR;
    }

    // 每个月天数的详细检查
    int days_in_month[] = {0, 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    // 闰年判断：能被4整除但不能被100整除，或者能被400整除
    if ((year % 4 == 0 && year % 100 != 0) || (year % 400 == 0)) {
        days_in_month[2] = 29;
    }

    if (day > days_in_month[month]) {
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