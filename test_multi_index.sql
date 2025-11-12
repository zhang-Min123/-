-- 测试多字段索引功能
-- 创建测试表
create table test_multi (id int, name char(20), age int, score float);

-- 插入测试数据
insert into test_multi values (1, 'Alice', 20, 95.5);
insert into test_multi values (2, 'Bob', 21, 88.0);
insert into test_multi values (3, 'Charlie', 20, 92.0);
insert into test_multi values (4, 'David', 22, 87.5);

-- 测试单字段索引（应该仍然工作）
create index idx_id on test_multi (id);

-- 测试多字段索引
create index idx_name_age on test_multi (name, age);

-- 测试三字段索引
create index idx_id_name_age on test_multi (id, name, age);

-- 查询测试（应该使用索引）
select * from test_multi where id = 1;
select * from test_multi where name = 'Alice';

-- 显示表结构
desc test_multi;

