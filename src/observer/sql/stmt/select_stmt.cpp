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
// Created by Wangyunlai on 2022/6/6.
//

#include "sql/stmt/select_stmt.h"
#include "common/lang/string.h"
#include "common/log/log.h"
#include "sql/stmt/filter_stmt.h"
#include "storage/db/db.h"
#include "storage/table/table.h"
#include "sql/parser/expression_binder.h"
#include "sql/expr/expression.h"

using namespace std;
using namespace common;

SelectStmt::~SelectStmt()
{
  if (nullptr != filter_stmt_) {
    delete filter_stmt_;
    filter_stmt_ = nullptr;
  }
}

RC SelectStmt::create(Db *db, SelectSqlNode &select_sql, Stmt *&stmt)
{
  if (nullptr == db) {
    LOG_WARN("invalid argument. db is null");
    return RC::INVALID_ARGUMENT;
  }

  BinderContext binder_context;

  // collect tables in `from` statement
  vector<Table *>                tables;
  unordered_map<string, Table *> table_map;
  for (size_t i = 0; i < select_sql.relations.size(); i++) {
    const char *table_name = select_sql.relations[i].c_str();
    if (nullptr == table_name) {
      LOG_WARN("invalid argument. relation name is null. index=%d", i);
      return RC::INVALID_ARGUMENT;
    }

    Table *table = db->find_table(table_name);
    if (nullptr == table) {
      LOG_WARN("no such table. db=%s, table_name=%s", db->name(), table_name);
      return RC::SCHEMA_TABLE_NOT_EXIST;
    }

    binder_context.add_table(table);
    tables.push_back(table);
    table_map.insert({table_name, table});
  }

  // collect query fields in `select` statement
  vector<unique_ptr<Expression>> bound_expressions;
  ExpressionBinder expression_binder(binder_context);
  
  for (unique_ptr<Expression> &expression : select_sql.expressions) {
    RC rc = expression_binder.bind_expression(expression, bound_expressions);
    if (OB_FAIL(rc)) {
      LOG_INFO("bind expression failed. rc=%s", strrc(rc));
      return rc;
    }
  }

  vector<unique_ptr<Expression>> group_by_expressions;
  for (unique_ptr<Expression> &expression : select_sql.group_by) {
    RC rc = expression_binder.bind_expression(expression, group_by_expressions);
    if (OB_FAIL(rc)) {
      LOG_INFO("bind expression failed. rc=%s", strrc(rc));
      return rc;
    }
  }

  Table *default_table = nullptr;
  if (tables.size() == 1) {
    default_table = tables[0];
  }

  // separate expression conditions and regular conditions
  vector<ConditionSqlNode> regular_conditions;
  vector<unique_ptr<Expression>> expression_conditions;
  
  for (ConditionSqlNode &condition : select_sql.conditions) {
    if (condition.left_is_expr || condition.right_is_expr) {
      // This is an expression condition, create ComparisonExpr
      if (condition.left_is_expr && condition.right_is_expr && condition.left_expr && condition.right_expr) {
        unique_ptr<Expression> left_expr = std::move(condition.left_expr);
        unique_ptr<Expression> right_expr = std::move(condition.right_expr);
        
        // Bind the expressions
        vector<unique_ptr<Expression>> left_bound;
        RC rc = expression_binder.bind_expression(left_expr, left_bound);
        if (OB_FAIL(rc)) {
          LOG_WARN("bind left expression failed. rc=%s", strrc(rc));
          return rc;
        }
        if (left_bound.size() != 1) {
          LOG_WARN("invalid left expression binding result");
          return RC::INVALID_ARGUMENT;
        }
        
        vector<unique_ptr<Expression>> right_bound;
        rc = expression_binder.bind_expression(right_expr, right_bound);
        if (OB_FAIL(rc)) {
          LOG_WARN("bind right expression failed. rc=%s", strrc(rc));
          return rc;
        }
        if (right_bound.size() != 1) {
          LOG_WARN("invalid right expression binding result");
          return RC::INVALID_ARGUMENT;
        }
        
        // Create ComparisonExpr
        ComparisonExpr *cmp_expr = new ComparisonExpr(condition.comp, std::move(left_bound[0]), std::move(right_bound[0]));
        expression_conditions.emplace_back(cmp_expr);
      }
    } else {
      // This is a regular condition
      regular_conditions.emplace_back(std::move(condition));
    }
  }

  // create filter statement in `where` statement (only for regular conditions)
  FilterStmt *filter_stmt = nullptr;
  RC          rc          = RC::SUCCESS;
  if (!regular_conditions.empty()) {
    rc = FilterStmt::create(db,
        default_table,
        &table_map,
        regular_conditions.data(),
        static_cast<int>(regular_conditions.size()),
        filter_stmt);
    if (rc != RC::SUCCESS) {
      LOG_WARN("cannot construct filter stmt");
      return rc;
    }
  }

  // everything alright
  SelectStmt *select_stmt = new SelectStmt();

  select_stmt->tables_.swap(tables);
  select_stmt->query_expressions_.swap(bound_expressions);
  select_stmt->filter_stmt_ = filter_stmt;
  select_stmt->group_by_.swap(group_by_expressions);
  select_stmt->expression_conditions_.swap(expression_conditions);
  stmt                      = select_stmt;
  return RC::SUCCESS;
}
