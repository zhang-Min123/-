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
// Created by Wangyunlai on 2022/12/14.
//

#include "common/log/log.h"
#include "sql/expr/expression.h"
#include "session/session.h"
#include "storage/index/index.h"
#include "storage/index/index_meta.h"
#include "storage/field/field_meta.h"
#include <map>
#include "sql/operator/aggregate_vec_physical_operator.h"
#include "sql/operator/calc_logical_operator.h"
#include "sql/operator/calc_physical_operator.h"
#include "sql/operator/delete_logical_operator.h"
#include "sql/operator/delete_physical_operator.h"
#include "sql/operator/explain_logical_operator.h"
#include "sql/operator/explain_physical_operator.h"
#include "sql/operator/expr_vec_physical_operator.h"
#include "sql/operator/group_by_vec_physical_operator.h"
#include "sql/operator/hash_join_physical_operator.h"
#include "sql/operator/index_scan_physical_operator.h"
#include "sql/operator/insert_logical_operator.h"
#include "sql/operator/insert_physical_operator.h"
#include "sql/operator/update_logical_operator.h"
#include "sql/operator/update_physical_operator.h"
#include "sql/operator/join_logical_operator.h"
#include "sql/operator/nested_loop_join_physical_operator.h"
#include "sql/operator/predicate_logical_operator.h"
#include "sql/operator/predicate_physical_operator.h"
#include "sql/operator/project_logical_operator.h"
#include "sql/operator/project_physical_operator.h"
#include "sql/operator/project_vec_physical_operator.h"
#include "sql/operator/table_get_logical_operator.h"
#include "sql/operator/table_scan_physical_operator.h"
#include "sql/operator/group_by_logical_operator.h"
#include "sql/operator/group_by_physical_operator.h"
#include "sql/operator/hash_group_by_physical_operator.h"
#include "sql/operator/scalar_group_by_physical_operator.h"
#include "sql/operator/table_scan_vec_physical_operator.h"
#include "sql/optimizer/physical_plan_generator.h"

using namespace std;

RC PhysicalPlanGenerator::create(LogicalOperator &logical_operator, unique_ptr<PhysicalOperator> &oper, Session* session)
{
  RC rc = RC::SUCCESS;

  switch (logical_operator.type()) {
    case LogicalOperatorType::CALC: {
      return create_plan(static_cast<CalcLogicalOperator &>(logical_operator), oper, session);
    } break;

    case LogicalOperatorType::TABLE_GET: {
      return create_plan(static_cast<TableGetLogicalOperator &>(logical_operator), oper, session);
    } break;

    case LogicalOperatorType::PREDICATE: {
      return create_plan(static_cast<PredicateLogicalOperator &>(logical_operator), oper, session);
    } break;

    case LogicalOperatorType::PROJECTION: {
      return create_plan(static_cast<ProjectLogicalOperator &>(logical_operator), oper, session);
    } break;

    case LogicalOperatorType::INSERT: {
      return create_plan(static_cast<InsertLogicalOperator &>(logical_operator), oper, session);
    } break;

    case LogicalOperatorType::DELETE: {
      return create_plan(static_cast<DeleteLogicalOperator &>(logical_operator), oper, session);
    } break;
    case LogicalOperatorType::UPDATE: {
      return create_plan(static_cast<UpdateLogicalOperator &>(logical_operator), oper, session);
    } break;

    case LogicalOperatorType::EXPLAIN: {
      return create_plan(static_cast<ExplainLogicalOperator &>(logical_operator), oper, session);
    } break;

    case LogicalOperatorType::JOIN: {
      return create_plan(static_cast<JoinLogicalOperator &>(logical_operator), oper, session);
    } break;

    case LogicalOperatorType::GROUP_BY: {
      return create_plan(static_cast<GroupByLogicalOperator &>(logical_operator), oper, session);
    } break;

    default: {
      ASSERT(false, "unknown logical operator type");
      return RC::INVALID_ARGUMENT;
    }
  }
  return rc;
}

RC PhysicalPlanGenerator::create_vec(LogicalOperator &logical_operator, unique_ptr<PhysicalOperator> &oper, Session* session)
{
  RC rc = RC::SUCCESS;

  switch (logical_operator.type()) {
    case LogicalOperatorType::TABLE_GET: {
      return create_vec_plan(static_cast<TableGetLogicalOperator &>(logical_operator), oper, session);
    } break;
    case LogicalOperatorType::PROJECTION: {
      return create_vec_plan(static_cast<ProjectLogicalOperator &>(logical_operator), oper, session);
    } break;
    case LogicalOperatorType::GROUP_BY: {
      return create_vec_plan(static_cast<GroupByLogicalOperator &>(logical_operator), oper, session);
    } break;
    case LogicalOperatorType::EXPLAIN: {
      return create_vec_plan(static_cast<ExplainLogicalOperator &>(logical_operator), oper, session);
    } break;
    default: {
      LOG_WARN("unknown logical operator type: %d", logical_operator.type());
      return RC::INVALID_ARGUMENT;
    }
  }
  return rc;
}

RC PhysicalPlanGenerator::create_plan(TableGetLogicalOperator &table_get_oper, unique_ptr<PhysicalOperator> &oper, Session* session)
{
  vector<unique_ptr<Expression>> &predicates = table_get_oper.predicates();
  Table *table = table_get_oper.table();

  Index *index = nullptr;
  // 用于存储匹配索引字段的条件：字段名 -> (值, 比较表达式)
  map<string, pair<Value, ComparisonExpr *>> matched_conditions;

  // 第一步：找到索引（通过第一个字段）
  for (auto &expr : predicates) {
    if (expr->type() == ExprType::COMPARISON) {
      auto comparison_expr = static_cast<ComparisonExpr *>(expr.get());
      // 简单处理，只处理等值(=)和不等值(<>)查询
      if (comparison_expr->comp() != EQUAL_TO && comparison_expr->comp() != NOT_EQUAL) {
        continue;
      }

      unique_ptr<Expression> &left_expr  = comparison_expr->left();
      unique_ptr<Expression> &right_expr = comparison_expr->right();
      
      if (left_expr->type() != ExprType::VALUE && right_expr->type() != ExprType::VALUE) {
        continue;
      }

      FieldExpr *field_expr = nullptr;
      ValueExpr *value_expr = nullptr;
      if (left_expr->type() == ExprType::FIELD) {
        field_expr = static_cast<FieldExpr *>(left_expr.get());
        value_expr = static_cast<ValueExpr *>(right_expr.get());
      } else if (right_expr->type() == ExprType::FIELD) {
        field_expr = static_cast<FieldExpr *>(right_expr.get());
        value_expr = static_cast<ValueExpr *>(left_expr.get());
      }

      if (field_expr == nullptr || value_expr == nullptr) {
        continue;
      }

      const Field &field = field_expr->field();
      Index *found_index = table->find_index_by_field(field.field_name());
      if (nullptr != found_index) {
        index = found_index;
        break;  // 找到索引后退出，后续会检查所有 predicates
      }
    }
  }

  // 第二步：如果找到了索引，检查所有 predicates，找出所有匹配该索引字段的条件
  if (index != nullptr) {
    const IndexMeta &index_meta = index->index_meta();
    const vector<string> &index_fields = index_meta.fields();
    
    for (auto &expr : predicates) {
      if (expr->type() == ExprType::COMPARISON) {
        auto comparison_expr = static_cast<ComparisonExpr *>(expr.get());
        if (comparison_expr->comp() != EQUAL_TO && comparison_expr->comp() != NOT_EQUAL) {
          continue;
        }

        unique_ptr<Expression> &left_expr  = comparison_expr->left();
        unique_ptr<Expression> &right_expr = comparison_expr->right();
        
        if (left_expr->type() != ExprType::VALUE && right_expr->type() != ExprType::VALUE) {
          continue;
        }

        FieldExpr *field_expr = nullptr;
        ValueExpr *value_expr = nullptr;
        if (left_expr->type() == ExprType::FIELD) {
          field_expr = static_cast<FieldExpr *>(left_expr.get());
          value_expr = static_cast<ValueExpr *>(right_expr.get());
        } else if (right_expr->type() == ExprType::FIELD) {
          field_expr = static_cast<FieldExpr *>(right_expr.get());
          value_expr = static_cast<ValueExpr *>(left_expr.get());
        }

        if (field_expr == nullptr || value_expr == nullptr) {
          continue;
        }

        const Field &field = field_expr->field();
        // 检查这个字段是否在索引中
        for (const string &idx_field : index_fields) {
          if (idx_field == field.field_name()) {
            matched_conditions[field.field_name()] = make_pair(value_expr->get_value(), comparison_expr);
            break;
          }
        }
      }
    }
  }

  if (index != nullptr && !matched_conditions.empty()) {
    IndexScanPhysicalOperator *index_scan_oper = nullptr;

    // 检查是否是多字段索引
    const IndexMeta &index_meta = index->index_meta();
    const vector<string> &index_fields = index_meta.fields();
    bool is_multi_field = index_fields.size() > 1;

    // 对于多字段索引，需要构建复合键
    Value left_key, right_key;
    bool use_exact_match = false;  // 是否使用精确匹配（所有字段都有等值条件）
    
    if (is_multi_field) {
      // 计算总键长度
      int total_key_len = 0;
      vector<const FieldMeta *> field_metas;
      for (const string &field_name : index_fields) {
        const FieldMeta *field = table->table_meta().field(field_name.c_str());
        if (field == nullptr) {
          LOG_WARN("Failed to find field in multi-field index. field=%s", field_name.c_str());
          index = nullptr;
          break;
        }
        total_key_len += field->len();
        field_metas.push_back(field);
      }
      
      if (index != nullptr) {
        // 检查有多少个索引字段有等值条件
        int matched_field_count = 0;
        for (const string &field_name : index_fields) {
          if (matched_conditions.find(field_name) != matched_conditions.end()) {
            auto &cond = matched_conditions[field_name];
            if (cond.second->comp() == EQUAL_TO) {
              matched_field_count++;
            }
          }
        }
        
        // 如果所有字段都有等值条件，使用精确匹配
        use_exact_match = (matched_field_count == static_cast<int>(index_fields.size()));
        
        // 构建复合键
        vector<char> key_data(total_key_len, 0);
        int offset = 0;
        
        for (size_t i = 0; i < index_fields.size(); ++i) {
          const string &field_name = index_fields[i];
          const FieldMeta *field = field_metas[i];
          
          auto it = matched_conditions.find(field_name);
          if (it != matched_conditions.end() && it->second.second->comp() == EQUAL_TO) {
            // 有等值条件，使用该值
            Value value_to_use = it->second.first;
            if (value_to_use.attr_type() != field->type()) {
              RC rc = Value::cast_to(value_to_use, field->type(), value_to_use);
              if (rc != RC::SUCCESS) {
                LOG_WARN("Failed to convert value type for field %s", field_name.c_str());
                index = nullptr;
                break;
              }
            }
            int copy_len = std::min(value_to_use.length(), field->len());
            memcpy(key_data.data() + offset, value_to_use.data(), copy_len);
          } else {
            // 没有等值条件，使用0填充（最小值）或0xFF填充（最大值）
            // 对于第一个没有匹配的字段，使用0填充，后续字段也使用0填充
          }
          offset += field->len();
        }
        
        if (index != nullptr) {
          if (use_exact_match) {
            // 精确匹配：所有字段都有值
            left_key.set_type(AttrType::CHARS);
            left_key.set_data(key_data.data(), total_key_len);
            right_key = left_key;  // 左右边界相同
          } else {
            // 范围匹配：只有部分字段有值
            // 构建左边界：有值的字段使用实际值，没有值的字段用0填充
            vector<char> left_key_data(key_data);
            // 构建右边界：有值的字段使用实际值，没有值的字段用0xFF填充
            vector<char> right_key_data(key_data);
            
            offset = 0;
            for (size_t i = 0; i < index_fields.size(); ++i) {
              const string &field_name = index_fields[i];
              const FieldMeta *field = field_metas[i];
              
              auto it = matched_conditions.find(field_name);
              if (it == matched_conditions.end() || it->second.second->comp() != EQUAL_TO) {
                // 没有等值条件，填充边界值
                memset(left_key_data.data() + offset, 0, field->len());
                memset(right_key_data.data() + offset, 0xFF, field->len());
              }
              offset += field->len();
            }
            
            left_key.set_type(AttrType::CHARS);
            left_key.set_data(left_key_data.data(), total_key_len);
            right_key.set_type(AttrType::CHARS);
            right_key.set_data(right_key_data.data(), total_key_len);
          }
        }
      }
    } else {
      // 单字段索引
      auto it = matched_conditions.begin();
      if (it != matched_conditions.end()) {
        left_key = it->second.first;
        right_key = left_key;
        use_exact_match = true;
      }
    }

    if (index != nullptr) {
      // 获取第一个匹配条件的比较类型（用于判断是等值还是不等值）
      ComparisonExpr *first_comp_expr = matched_conditions.begin()->second.second;
      
      // [核心修改开始] 根据比较类型决定扫描范围
      if (first_comp_expr->comp() == EQUAL_TO) {
        if (use_exact_match) {
          // 精确匹配：所有索引字段都有等值条件
          index_scan_oper = new IndexScanPhysicalOperator(table,
              index,
              table_get_oper.read_write_mode(),
              &left_key, true,   // left_inclusive = true
              &right_key, true); // right_inclusive = true
          LOG_TRACE("use exact index scan for EQUAL_TO, multi_field=%d", is_multi_field);
        } else {
          // 范围匹配：只有部分字段有等值条件
          index_scan_oper = new IndexScanPhysicalOperator(table,
              index,
              table_get_oper.read_write_mode(),
              &left_key, true,   // left_inclusive = true
              &right_key, true); // right_inclusive = true
          LOG_TRACE("use range index scan for EQUAL_TO on multi-field index");
        }
      } else if (first_comp_expr->comp() == NOT_EQUAL) {
        // 不等查询：全索引扫描 (-∞, +∞)，依靠后续的 filter 过滤
        index_scan_oper = new IndexScanPhysicalOperator(table,
            index,
            table_get_oper.read_write_mode(),
            nullptr, false, // left bound = -∞
            nullptr, false);// right bound = +∞
        LOG_TRACE("use full index scan for NOT_EQUAL");
      }
      // [核心修改结束]

      if (index_scan_oper != nullptr) {
          index_scan_oper->set_predicates(std::move(predicates));
          oper = unique_ptr<PhysicalOperator>(index_scan_oper);
      } else {
          // Fallback (理论上不会走到这里，除非有新的操作符未处理)
          index = nullptr; 
      }
    }
  }
  
  // 如果没有索引，或者上面的创建失败回退了
  if (index == nullptr) {
    auto table_scan_oper = new TableScanPhysicalOperator(table, table_get_oper.read_write_mode());
    table_scan_oper->set_predicates(std::move(predicates));
    oper = unique_ptr<PhysicalOperator>(table_scan_oper);
    LOG_TRACE("use table scan");
  }

  return RC::SUCCESS;
}

RC PhysicalPlanGenerator::create_plan(PredicateLogicalOperator &pred_oper, unique_ptr<PhysicalOperator> &oper, Session* session)
{
  vector<unique_ptr<LogicalOperator>> &children_opers = pred_oper.children();
  ASSERT(children_opers.size() == 1, "predicate logical operator's sub oper number should be 1");

  LogicalOperator &child_oper = *children_opers.front();

  unique_ptr<PhysicalOperator> child_phy_oper;
  RC                           rc = create(child_oper, child_phy_oper, session);
  if (rc != RC::SUCCESS) {
    LOG_WARN("failed to create child operator of predicate operator. rc=%s", strrc(rc));
    return rc;
  }

  vector<unique_ptr<Expression>> &expressions = pred_oper.expressions();
  ASSERT(expressions.size() == 1, "predicate logical operator's children should be 1");

  unique_ptr<Expression> expression = std::move(expressions.front());
  oper = unique_ptr<PhysicalOperator>(new PredicatePhysicalOperator(std::move(expression)));
  oper->add_child(std::move(child_phy_oper));
  return rc;
}

RC PhysicalPlanGenerator::create_plan(ProjectLogicalOperator &project_oper, unique_ptr<PhysicalOperator> &oper, Session* session)
{
  vector<unique_ptr<LogicalOperator>> &child_opers = project_oper.children();

  unique_ptr<PhysicalOperator> child_phy_oper;

  RC rc = RC::SUCCESS;
  if (!child_opers.empty()) {
    LogicalOperator *child_oper = child_opers.front().get();

    rc = create(*child_oper, child_phy_oper, session);
    if (OB_FAIL(rc)) {
      LOG_WARN("failed to create project logical operator's child physical operator. rc=%s", strrc(rc));
      return rc;
    }
  }

  auto project_operator = make_unique<ProjectPhysicalOperator>(std::move(project_oper.expressions()));
  if (child_phy_oper) {
    project_operator->add_child(std::move(child_phy_oper));
  }

  oper = std::move(project_operator);

  LOG_TRACE("create a project physical operator");
  return rc;
}

RC PhysicalPlanGenerator::create_plan(InsertLogicalOperator &insert_oper, unique_ptr<PhysicalOperator> &oper, Session* session)
{
  Table                  *table           = insert_oper.table();
  vector<Value>          &values          = insert_oper.values();
  InsertPhysicalOperator *insert_phy_oper = new InsertPhysicalOperator(table, std::move(values));
  oper.reset(insert_phy_oper);
  return RC::SUCCESS;
}

RC PhysicalPlanGenerator::create_plan(DeleteLogicalOperator &delete_oper, unique_ptr<PhysicalOperator> &oper, Session* session)
{
  vector<unique_ptr<LogicalOperator>> &child_opers = delete_oper.children();

  unique_ptr<PhysicalOperator> child_physical_oper;

  RC rc = RC::SUCCESS;
  if (!child_opers.empty()) {
    LogicalOperator *child_oper = child_opers.front().get();

    rc = create(*child_oper, child_physical_oper, session);
    if (rc != RC::SUCCESS) {
      LOG_WARN("failed to create physical operator. rc=%s", strrc(rc));
      return rc;
    }
  }

  oper = unique_ptr<PhysicalOperator>(new DeletePhysicalOperator(delete_oper.table()));

  if (child_physical_oper) {
    oper->add_child(std::move(child_physical_oper));
  }
  return rc;
}

RC PhysicalPlanGenerator::create_plan(UpdateLogicalOperator &update_oper, unique_ptr<PhysicalOperator> &oper, Session* session)
{
  vector<unique_ptr<LogicalOperator>> &child_opers = update_oper.children();
  unique_ptr<PhysicalOperator> child_physical_oper;
  RC rc = RC::SUCCESS;
  if (!child_opers.empty()) {
    LogicalOperator *child_oper = child_opers.front().get();
    rc = create(*child_oper, child_physical_oper, session);
    if (rc != RC::SUCCESS) {
      LOG_WARN("failed to create physical operator. rc=%s", strrc(rc));
      return rc;
    }
  }

  auto *phy = new UpdatePhysicalOperator(update_oper.table(), update_oper.field_meta(), update_oper.value());
  oper = unique_ptr<PhysicalOperator>(phy);
  if (child_physical_oper) {
    oper->add_child(std::move(child_physical_oper));
  }
  return rc;
}

RC PhysicalPlanGenerator::create_plan(ExplainLogicalOperator &explain_oper, unique_ptr<PhysicalOperator> &oper, Session* session)
{
  vector<unique_ptr<LogicalOperator>> &child_opers = explain_oper.children();

  RC rc = RC::SUCCESS;

  unique_ptr<PhysicalOperator> explain_physical_oper(new ExplainPhysicalOperator);
  for (unique_ptr<LogicalOperator> &child_oper : child_opers) {
    unique_ptr<PhysicalOperator> child_physical_oper;
    rc = create(*child_oper, child_physical_oper, session);
    if (rc != RC::SUCCESS) {
      LOG_WARN("failed to create child physical operator. rc=%s", strrc(rc));
      return rc;
    }

    explain_physical_oper->add_child(std::move(child_physical_oper));
  }

  oper = std::move(explain_physical_oper);
  return rc;
}

RC PhysicalPlanGenerator::create_plan(JoinLogicalOperator &join_oper, unique_ptr<PhysicalOperator> &oper, Session* session)
{
  RC rc = RC::SUCCESS;

  vector<unique_ptr<LogicalOperator>> &child_opers = join_oper.children();
  if (child_opers.size() != 2) {
    LOG_WARN("join operator should have 2 children, but have %d", child_opers.size());
    return RC::INTERNAL;
  }
  if (session->hash_join_on() && can_use_hash_join(join_oper)) {
    // your code here
  } else {
    unique_ptr<PhysicalOperator> join_physical_oper(new NestedLoopJoinPhysicalOperator());
    for (auto &child_oper : child_opers) {
      unique_ptr<PhysicalOperator> child_physical_oper;
      rc = create(*child_oper, child_physical_oper, session);
      if (rc != RC::SUCCESS) {
        LOG_WARN("failed to create physical child oper. rc=%s", strrc(rc));
        return rc;
      }

      join_physical_oper->add_child(std::move(child_physical_oper));
    }

    oper = std::move(join_physical_oper);
  }
  return rc;
}

bool PhysicalPlanGenerator::can_use_hash_join(JoinLogicalOperator &join_oper)
{
  // your code here
  return false;
}

RC PhysicalPlanGenerator::create_plan(CalcLogicalOperator &logical_oper, unique_ptr<PhysicalOperator> &oper, Session* session)
{
  RC rc = RC::SUCCESS;

  CalcPhysicalOperator *calc_oper = new CalcPhysicalOperator(std::move(logical_oper.expressions()));
  oper.reset(calc_oper);
  return rc;
}

RC PhysicalPlanGenerator::create_plan(GroupByLogicalOperator &logical_oper, unique_ptr<PhysicalOperator> &oper, Session* session)
{
  RC rc = RC::SUCCESS;

  vector<unique_ptr<Expression>> &group_by_expressions = logical_oper.group_by_expressions();
  unique_ptr<GroupByPhysicalOperator> group_by_oper;
  if (group_by_expressions.empty()) {
    group_by_oper = make_unique<ScalarGroupByPhysicalOperator>(std::move(logical_oper.aggregate_expressions()));
  } else {
    group_by_oper = make_unique<HashGroupByPhysicalOperator>(std::move(logical_oper.group_by_expressions()),
        std::move(logical_oper.aggregate_expressions()));
  }

  ASSERT(logical_oper.children().size() == 1, "group by operator should have 1 child");

  LogicalOperator             &child_oper = *logical_oper.children().front();
  unique_ptr<PhysicalOperator> child_physical_oper;
  rc = create(child_oper, child_physical_oper, session);
  if (OB_FAIL(rc)) {
    LOG_WARN("failed to create child physical operator of group by operator. rc=%s", strrc(rc));
    return rc;
  }

  group_by_oper->add_child(std::move(child_physical_oper));

  oper = std::move(group_by_oper);
  return rc;
}

RC PhysicalPlanGenerator::create_vec_plan(TableGetLogicalOperator &table_get_oper, unique_ptr<PhysicalOperator> &oper, Session* session)
{
  vector<unique_ptr<Expression>> &predicates = table_get_oper.predicates();
  Table *table = table_get_oper.table();
  TableScanVecPhysicalOperator *table_scan_oper = new TableScanVecPhysicalOperator(table, table_get_oper.read_write_mode());
  table_scan_oper->set_predicates(std::move(predicates));
  oper = unique_ptr<PhysicalOperator>(table_scan_oper);
  LOG_TRACE("use vectorized table scan");

  return RC::SUCCESS;
}

RC PhysicalPlanGenerator::create_vec_plan(GroupByLogicalOperator &logical_oper, unique_ptr<PhysicalOperator> &oper, Session* session)
{
  RC rc = RC::SUCCESS;
  unique_ptr<PhysicalOperator> physical_oper = nullptr;
  if (logical_oper.group_by_expressions().empty()) {
    physical_oper = make_unique<AggregateVecPhysicalOperator>(std::move(logical_oper.aggregate_expressions()));
  } else {
    physical_oper = make_unique<GroupByVecPhysicalOperator>(
      std::move(logical_oper.group_by_expressions()), std::move(logical_oper.aggregate_expressions()));

  }

  ASSERT(logical_oper.children().size() == 1, "group by operator should have 1 child");

  LogicalOperator             &child_oper = *logical_oper.children().front();
  unique_ptr<PhysicalOperator> child_physical_oper;
  rc = create_vec(child_oper, child_physical_oper, session);
  if (OB_FAIL(rc)) {
    LOG_WARN("failed to create child physical operator of group by(vec) operator. rc=%s", strrc(rc));
    return rc;
  }

  physical_oper->add_child(std::move(child_physical_oper));

  oper = std::move(physical_oper);
  return rc;

  return RC::SUCCESS;
}

RC PhysicalPlanGenerator::create_vec_plan(ProjectLogicalOperator &project_oper, unique_ptr<PhysicalOperator> &oper, Session* session)
{
  vector<unique_ptr<LogicalOperator>> &child_opers = project_oper.children();

  unique_ptr<PhysicalOperator> child_phy_oper;

  RC rc = RC::SUCCESS;
  if (!child_opers.empty()) {
    LogicalOperator *child_oper = child_opers.front().get();
    rc                          = create_vec(*child_oper, child_phy_oper, session);
    if (rc != RC::SUCCESS) {
      LOG_WARN("failed to create project logical operator's child physical operator. rc=%s", strrc(rc));
      return rc;
    }
  }

  auto project_operator = make_unique<ProjectVecPhysicalOperator>(std::move(project_oper.expressions()));

  if (child_phy_oper != nullptr) {
    vector<Expression *> expressions;
    for (auto &expr : project_operator->expressions()) {
      expressions.push_back(expr.get());
    }
    auto expr_operator = make_unique<ExprVecPhysicalOperator>(std::move(expressions));
    expr_operator->add_child(std::move(child_phy_oper));
    project_operator->add_child(std::move(expr_operator));
  }

  oper = std::move(project_operator);

  LOG_TRACE("create a project physical operator");
  return rc;
}


RC PhysicalPlanGenerator::create_vec_plan(ExplainLogicalOperator &explain_oper, unique_ptr<PhysicalOperator> &oper, Session* session)
{
  vector<unique_ptr<LogicalOperator>> &child_opers = explain_oper.children();

  RC rc = RC::SUCCESS;
  // reuse `ExplainPhysicalOperator` in explain vectorized physical plan
  unique_ptr<PhysicalOperator> explain_physical_oper(new ExplainPhysicalOperator);
  for (unique_ptr<LogicalOperator> &child_oper : child_opers) {
    unique_ptr<PhysicalOperator> child_physical_oper;
    rc = create_vec(*child_oper, child_physical_oper, session);
    if (rc != RC::SUCCESS) {
      LOG_WARN("failed to create child physical operator. rc=%s", strrc(rc));
      return rc;
    }

    explain_physical_oper->add_child(std::move(child_physical_oper));
  }

  oper = std::move(explain_physical_oper);
  return rc;
}

