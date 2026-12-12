# 书店管理系统总体设计
- 项目名称：Bookstore-2026
- 文档作者：reverSilly
- 修订记录：见 §8

## 1. 程序功能概述

本系统为命令行书店管理系统，服务游客、顾客（{1}）、员工（{3}）、店主（{7}）
四类身份，提供账户管理、图书检索与购买、进货与信息维护、财务与日志查询功能。
支持嵌套登录，指令作用于登录栈顶身份；未登录时视为内置游客身份（{0}）。
全部业务数据持久化于外存，跨程序运行保留。

功能清单与业务约束详见[需求分析文档](requirement-analysis.md)，
指令格式与输出以《标准要求》为准。

## 2. 主体逻辑说明

### 2.1 启动

1. 打开存储文件，检查全局 meta 的 magic；
2. 首次运行（无有效 magic）：初始化文件结构，向事件日志追加店主账户 root / sjtu / {7} 创建事件；
3. 再次运行：校验 version / hash_version，直接使用既有投影（全局 meta 中记录各投影的 applied_offset）。

### 2.2 命令循环

```
读入一行（EOF 则退出）
→ 解析：分词、语法与交互级格式校验（parser）
→ 域执行：鉴权（auth）+ 语义级业务校验（经 projection_manager 读投影 / 读 session）
          → 通过后构造事件追加到 EventLog，或更新 session
→ 渲染：交互层按格式规则输出结果（renderer）
```

- 任一步失败抛出业务异常，主循环捕获后统一输出 `Invalid\n`；
- 投影层在任何读操作前按需同步该投影
  （由 projection_manager 按全局 meta 中的 applied_offset 拉取 `[applied_offset, log.size())` 逐条 apply，跳过无关事件）；
- 纯会话操作（logout/quit）与纯日志明细查询（report/log）不触发投影同步；`show finance` 走财务投影懒同步。

### 2.3 读写路径

- **写路径**：域执行校验通过后构造完整事件并追加到 EventLog（一次落盘），即返回成功。
  写路径不负责、也不感知投影同步。
- **读路径**：经 projection_manager 借用投影时，该投影先按需同步；日志明细查询直接读事件日志。
- 事件日志 append-only，永不截断、永不改写。

### 2.4 退出

quit / exit / EOF：清空登录栈（会话易失，无需落盘），正常终止。
投影允许落后于日志——下次启动由懒同步补齐，正确性不受影响。

## 3. 代码文件结构
```
Bookstore-2026/
├── include/
│   ├── schema/       记录与事件 POD 定义（header-only）
│   ├── storage/      MemoryRiver / HashMap / MultiHashMap（模板，header-only）
│   ├── log/          EventLog：事件追加 / 按序号读取
│   ├── projection/   AccountProjection / BookProjection / FinanceProjection / ProjectionManager
│   ├── state/        session / auth
│   ├── executor/     Executor（统一域执行器，实现按 user / book / report 分文件）
│   ├── cli/          parser（文本→Command）/ renderer（Result→文本）
│   └── util/         定点金额、字符集校验、异常类型
├── src/              与 include 对应的实现 + main.cpp
├── tests/            doctest 单元测试（vendor/doctest.h）
├── docs/             需求分析 / 总体设计
└── CMakeLists.txt    目标 code；sanitizer/测试为可选开关，默认关闭
```

schema 与 storage 为纯 POD / 模板，src/ 下无对应目录。

main 职责：组装各模块、驱动命令循环。
依赖方向单向：cli → executor → {session, auth, projection_manager, log}，
auth → {session, projection_manager}，projection_manager → {projection, log, storage}，
projection → storage，log → storage；schema 被各层引用，log 与 projection 无反向依赖。

## 4. 功能设计

| 模块 | 职责 | 
|---|---|
| parser | 读入、分词、语法与交互级格式校验，文本 → Command | 
| renderer | Result/异常 → 文本，格式规则的唯一输出点（含 Invalid） | 
| auth | 结合 session 栈顶与账户投影权限，校验指令所需最低权限 | 
| executor | 统一域执行器（按 user/book/report 分方法）：语义级业务校验、构造并追加事件、维护 session | 
| session | 登录栈（每帧 UserID + 选中图书稳定 object_id），易失；快照 restore/merge 时由 executor 清空 | 
| log | EventLog：事件追加、按 0-based 序号读取、size；MemoryRiver\<Event\> 之上的薄包装，不含投影/快照逻辑 | 
| projection | Account / Book / Finance 投影：磁盘哈希、紧致图书记录与财务前缀和；提供 apply(event) 与只读查询接口 | 
| projection_manager | 持有全局 meta 与各投影，按需同步 `[applied_offset, log.size())` 并借出投影只读引用；承载快照/restore/merge 的解释与重建 | 
| util | 定点金额、定长串清零拷贝、校验与异常工具 | 

协作纪律：

1. **校验分层**：parser 负责交互级语法与格式校验；executor（含 auth）负责依赖状态的语义级校验，通过后构造完整事件写入 log（唯一写点），写路径 append 即结束。
2. 域执行只认 Command、返回结构化 Result 不返回字符串；失败抛业务异常，
   渲染归 renderer。此边界使 GUI 前端可整体替换 cli 层而不动主体（见 §7）。
3. log 与投影为**单向拉取**：log 不持有投影引用，不做通知或回调；
   经 projection_manager 借用某投影时，按全局 meta 中对应 applied_offset 拉取
   `[applied_offset, log.size())` 逐条 apply，先写投影数据后更新 meta。
4. 快照操作（CREATE/RESTORE/DELETE/MERGE）作为普通事件进入日志，
   log 对其内容无感知；解释与重建归 projection_manager，清空登录栈归 executor。

功能结构图：

```mermaid
flowchart TD
    CLI[cli parser/renderer] --> EX[Executor: user/book/report]
    EX --> AUTH[auth]
    EX --> SESS[session 易失]
    EX --> PM[projection_manager + meta]
    EX -. 构造并追加事件 .-> J[log EventLog]
    AUTH --> SESS
    AUTH --> PM
    PM --> P[Account/Book/Finance Projection]
    PM -. 区间拉取 .-> J
    P --> ST[storage MemoryRiver/HashMap/MultiHashMap]
    J --> ST
```

## 5. 数据库设计

### 5.1 存储方案与理由

**方案：event-sourcing + 磁盘哈希/紧致记录投影 + 财务前缀和投影。**

- 事件日志为唯一事实源：append-only 定长事件文件，记录全部操作与交易；
- 投影为可重建的物化视图：单值映射用开放定址线性探测哈希（`HashMap`），
  多值二级索引复用前置作业的有序块链哈希（`MultiHashMap`），
  图书本体与财务前缀和用紧致 `MemoryRiver`，无内存主存、无全局有序磁盘结构；
- 懒同步：写只追加事件；读投影前补应用未处理事件。每次写仅一处落盘，
  不存在双写一致性问题；崩溃后投影落后多少都可由日志补齐。

理由：

1. 日志/报表类需求（财务报表、员工报告、系统日志）天然是事件流的读取视图，
   `show finance` 经轻量前缀和投影做到 O(1)，避免大日志重复扫盘超时；
2. 点查用哈希 O(1)，无参 show 顺序扫描紧致图书文件（零空槽开销），
   show 的 ISBN 升序在查询期对结果集排序完成（临时结果集不违反内存禁令）；
3. 为快照/容错 bonus 预留自然扩展点（见 §7）。

存储底座复用本人前置作业的 MemoryRiver（定长记录文件）与
MultiHashMap（磁盘哈希 + 4KB 有序块链），并新增单文件线性探测 HashMap（见 5.4）。

### 5.2 文件清单

| 逻辑库 | wrapper | 键 → 值 | 用途 | 物理文件数 | 
|---|---|---|---|---|
| 事件日志 | MemoryRiver\<Event\> | — | append-only 唯一事实源 | 1 | 
| 全局 meta | MemoryRiver\<Meta\> 单记录 | — | magic / version / 各投影 applied_offset 槽位 | 1 | 
| 账户 | HashMap 单值 | UserID → AccountRecord | 账户点查 | 1 | 
| 图书本体 | MemoryRiver<BookRecord> | — | 紧致存储，无参 show 顺序扫描 | 1 | 
| 图书 ID 索引 | HashMap 单值 | object_id → slot_idx | 稳定逻辑 ID 到图书物理槽位映射 | 1 | 
| ISBN 索引 | HashMap 单值 | ISBN → object_id | 按 ISBN 点查与查重 | 1 | 
| 书名索引 | MultiHashMap 多值 | 书名 → object_id | 按书名检索（4KB 有序块链） | 3 | 
| 作者索引 | MultiHashMap 多值 | 作者 → object_id | 按作者检索（4KB 有序块链） | 3 | 
| 关键词索引 | MultiHashMap 多值 | 关键词 → object_id | 按关键词检索（| 拆分逐段插入） | 3 | 
| 财务前缀和 | MemoryRiver<FinancePrefix> | — | 累计收入/支出，`show finance` O(1) | 1 | 
| **合计** |  |  |  | **16** | 

要点：

* 单值哈希采用单文件开放定址线性探测（`HashMap`），节约文件数；
  三张多值二级索引直接复用前置作业三文件有序块链（`MultiHashMap`），兼顾热键删改与 I/O 局部性；

* 图书本体独立存放在紧致 `MemoryRiver<BookRecord>`，无参 show 只读实际存活记录（零空槽开销），
  逻辑 `object_id` 经轻量 `HashMap<object_id, slot_idx>` 映射，改 ISBN 仅更新 ISBN 索引与本体记录；

* 快照元数据 0 文件：承载于事件载荷，manager 扫日志重建；
  manager 内存中的元数据表为日志的派生缓存（可重建、量小），与 session 同性质；

* 财务明细与员工/系统日志查询直接读事件日志，不产生额外文件；

* 预算 16 ≤ 20，余量 4：留给容错 last-seq 辅助文件、
  或快照方案与助教讨论后可能要求的独立元数据文件。

### 5.3 记录布局

通用纪律：全部记录 trivially copyable（static_assert 验证）；构造前清零（memset/值初始化）
保证尾部与 padding 字节确定；字符串 NUL 结尾；金额用 int64 存。

**AccountRecord**，约 94 字节：

| 字段 | 类型 | 字节 | 说明 |
|---|---|---|---|
| user_id | char\[31\] | 31 | ≤30，字母数字下划线 | 
| password | char\[31\] | 31 | 同上 | 
| username | char\[31\] | 31 | ≤30，可见 ASCII | 
| privilege | uint8 | 1 | {0,1,3,7} | 

**BookRecord**，约 224 字节（含对齐填充）：

| 字段 | 类型 | 字节 | 说明 | 
|---|---|---|---| 
| stock | int64 | 8 | 累计库存可超 2^31−1（输入约束是单次的） | 
| price | int64 | 8 | 分 | 
| isbn | char\[21\] | 21 | ≤20，可见 ASCII；未来快照删书以 `isbn[0]=='\0'` 标记无效槽 | 
| name | char\[61\] | 61 | ≤60，无双引号 | 
| author | char\[61\] | 61 | 同上 | 
| keyword | char\[61\] | 61 | 整串存储，输出保持输入顺序；索引按 | 拆分 | 

**FinancePrefix**（财务前缀和），16 字节：

| 字段 | 类型 | 字节 | 说明 | 
|---|---|---|---|
| cum_income | int64 | 8 | 截至本笔交易的累计收入（分） | 
| cum_expense | int64 | 8 | 截至本笔交易的累计支出（分） | 

**EventHeader**（公共头，不含 type，事件类型由载荷 variant 唯一判别），约 80 字节：

| 字段 | 类型 | 字节 | 说明 | 
|---|---|---|---|
| seq | uint64 | 8 | 0-based 逻辑序号 = 日志槽下标 | 
| object_id | int64 | 8 | 对象稳定 ID；创建类事件取本事件 seq，无对象操作填 -1 | 
| object_kind | uint8 | 1 | account / book / snapshot / none | 
| operator_id | char\[31\] | 31 | 操作者 UserID（登录栈顶；避开 C++ 关键字 operator） | 
| key | char\[31\] | 31 | 对象键文本；改键事件存**旧值** | 

**Event 载荷**（std::variant，各成员定长 POD）：

| 类型 | 字段 | 字节 | 说明 | 
|---|---|---|---| 
| AccountCreate | password\[31\] + username\[31\] + privilege u8 | 63 | register/useradd/root 初始化共用 | 
| AccountPasswd | new_password\[31\] | 31 | 旧密码是鉴权凭据非状态，不落盘 | 
| AccountDelete | 空 | 1 | 键在公共头 | 
| BookCreate | 空 | 1 | select 建 stub，ISBN 在公共头，余字段默认 0/空 | 
| BookModify | price i64 + mask u8 + isbn\[21\] + name\[61\] + author\[61\] + keyword\[61\] | 216 | 绝对值；mask 标记本次改了哪些字段，未置位字段忽略；新 ISBN 在载荷、旧 ISBN 在公共头 key | 
| BookBuy | quantity i64 + amount i64 | 16 | 差量；amount = 购买时 price×quantity，后续改价不影响财务历史 | 
| BookImport | quantity i64 + total_cost i64 | 16 | 差量 | 
| SnapshotCreate | snapshot_id u64 + parent_id u64 | 16 | 基准 offset = 本事件 seq + 1，不另存 | 
| SnapshotRestore / Delete | snapshot_id u64 | 8 | 预留 | 
| SnapshotMerge | left_id u64 + right_id u64 | 16 | 预留（A 班） | 

Event = 公共头 + variant，当前约 304 字节（variant 尺寸随实现定，
static_assert 锁定各 POD 尺寸与 trivially copyable；Event 整体尺寸纳入
meta 的 version 检查）。1e5 事件约 30 MB，为运行时文件，不入仓库。

**Meta**（全局单记录文件），64 字节：

| 字段 | 类型 | 字节 | 说明 | 
|---|---|---|---| 
| magic | uint64 | 8 | 初始化判定 | 
| version | u32 | 4 | 存储格式版本（含记录尺寸） | 
| hash_version | u32 | 4 | 哈希算法标识（FNV-1a） | 
| account_offset | uint64 | 8 | 账户投影 applied_offset（`[0, offset)`） | 
| book_offset | uint64 | 8 | 图书投影 applied_offset（`[0, offset)`） | 
| finance_offset | uint64 | 8 | 财务投影 applied_offset（`[0, offset)`） | 
| reserved | uint64\[3\] | 24 | 容错/快照扩展预留 | 

决策点（显式记录，默认值已定）：

- **中文字段宽度**：默认不做中文 bonus，name/author/keyword 按 61 字节；
  若做，三字段改 char\[241\]（60 字符 × UTF-8 最多 4 字节 + NUL），
  BookRecord/BookModify 尺寸联动，version 递增。实现前定夺，避免改磁盘格式。
- **会话类事件**：su/logout/选中态易失，不产生事件；report employee/log
  bonus 的"谁干了什么"由既有事件的 operator_id + 载荷类型满足。若需登录历史，
  增补会话事件类型（投影对其 no-op），不影响现有格式。

### 5.4 索引与哈希语义

存储层组件与契约：

1. **单值表 `HashMap`（新增，1 文件）**：开放定址线性探测，容量按 $10^5$ 上界取质数
   （如 `262147`，保证负载因子 $\alpha \le 0.4$，不扩容）；槽位采用三态标记
   `Empty=0 / Occupied=1 / Tombstone=2`，首次建表直接扩展为全 0 稀疏文件（零初始化开销）；
   删除置 `Tombstone` 不截断探测链，插入复用探测路径上首个 `Tombstone`；
   哈希委托给 `Hash` functor，默认提供清零后 `bit_cast` FNV-1a。

2. **多值表 `MultiHashMap`（复用前置作业，3 文件）**：`bucket`（65537 桶）+ `key` +
   4KB 有序 `block` 链；同检索键下的 `object_id` 在块内有序存储（单块约 500 条），
   热键删改与查询均为 $O(k / 500)$，具备良好磁盘局部性；复用时补齐前置作业的长度越界检查。

3. **图书本体与全量扫描**：`BookRecord` 紧致存入 `MemoryRiver<BookRecord>`，
   无参 show 直接顺序扫描该文件（跳过 `isbn[0]=='\0'` 无效槽），O(实际图书数)，无空槽扫描开销。

语义契约：

- 空字符串不写入 name/author/keyword 二级索引，避免新建图书的默认空字段聚成退化热键；
- 二级索引删旧插新由 BookProjection 统一负责，Executor 不手工维护索引；
- 存储层对事件/版本语义零感知：magic / version / applied_offset 归全局
  meta 文件（ProjectionManager 所有），初始化判定由 meta 的 magic 负责；
- 写序纪律见 5.5：先写投影数据文件，后更新 meta 中该投影的 offset 槽。

### 5.5 一致性

- **0-based 半开区间与每投影独立 offset**：全局 meta 为各投影独立记录 applied_offset，
  语义为 `[0, applied_offset)` 已应用（初始 0）；同步拉取 `[applied_offset, log.size())`，
  无关事件跳过。
- **按需同步（Sync-on-Borrow）**：向 ProjectionManager 借用某投影只读引用时触发，
  同步粒度为单个投影；纯会话操作与日志明细查询不触发同步。
- **对象 ID 确定性**：object_id 由 Executor 构造创建事件时赋为当前 `log.size()`（即事件自身 seq），
  在 append-only 日志中跨快照分叉全局唯一；投影纯函数折叠，不分配 ID。
- **写序纪律**：
  - 写路径：事件追加落盘后才返回成功——事件是事实，先于一切；
  - 同步时：先写投影数据记录，后更新全局 meta 中该投影的 applied_offset。
    崩溃时宁可 offset 落后（下次同步补齐），不可超前（丢事件）。
- 正常退出允许各投影落后于日志，下次启动后的首次读触发补齐，正确性不受影响。
- 已知限制：同步中途崩溃后，重放会重复应用非幂等事件（如扣库存）。
  主体不处理（OJ 正常关闭程序）；容错 bonus 以逐事件落 offset 或
  记录级 last-seq 解决（见 §7）。
- buy 库存不足按失败处理（标准未明示，暂且按 Invalid 处理）。

## 6. 类 / 结构体设计

本节仅描述各类的职责、状态不变量与对外契约（具体模板参数与签名以实现为准）。
全系统无全局单例，由 main 在栈上按依赖序装配并注入引用。

### 6.1 类关系图

```mermaid
classDiagram
    class Main
    class Parser
    class Renderer
    class Executor
    class Auth
    class Session
    class ProjectionManager
    class AccountProjection
    class BookProjection
    class FinanceProjection
    class EventLog
    class HashMap
    class MultiHashMap
    class MemoryRiver

    Main --> Parser
    Main --> Renderer
    Main --> Executor
    Main --> ProjectionManager
    Executor --> Session
    Executor --> Auth
    Executor --> ProjectionManager
    Executor --> EventLog
    Auth --> Session
    Auth --> ProjectionManager
    ProjectionManager --> AccountProjection
    ProjectionManager --> BookProjection
    ProjectionManager --> FinanceProjection
    ProjectionManager --> EventLog
    ProjectionManager --> MemoryRiver
    AccountProjection --> HashMap
    BookProjection --> MemoryRiver
    BookProjection --> HashMap
    BookProjection --> MultiHashMap
    FinanceProjection --> MemoryRiver
    EventLog --> MemoryRiver
    HashMap --> MemoryRiver
    MultiHashMap --> MemoryRiver

```

### 6.2 各层契约

**存储与日志层（storage / log）**

| 类 / 结构体 | 状态与不变量 | 对外契约 | 
|---|---|---| 
| MemoryRiver<T> | 持有二进制文件流与记录数 size；要求 T trivially copyable；文件不存在则创建，存在则按文件字节数推算 size；无 header，偏移 = index\*sizeof(T) | 批量填充 / 稀疏扩展、尾插返回下标、按索引读写、获取 size、截断清空（快照重建预留） | 
| HashMap<K,V,Hash,Cap> | 单文件线性探测表（基于 MemoryRiver<Slot>），三态槽（Empty=0/Occupied=1/Tombstone=2）；Cap 取 262147 控载；默认清零 bit_cast FNV-1a | 单值点查、插入或原地更新（复用 Tombstone）、按精确键删除（置 Tombstone） | 
| MultiHashMap<K,V,NBucket> | 复用前置作业三文件结构（bucket + key + 4KB 有序 block 链）；同 K 下 V 块内有序，支持裂块 | 插入 `(K, V)`、删除精确 `(K, V)`、按 K 迭代读取全部关联 V | 
| EventLog | 持有 MemoryRiver<Event>；append-only；seq = 0-based 槽下标 | 追加完整 Event、按 seq 随机读、获取 size、区间 `[begin, end)` 遍历 | 

**投影与状态层（projection / state）**

| 类 / 结构体 | 状态与不变量 | 对外契约 | 
|---|---|---| 
| AccountProjection | 持有 `UserID → AccountRecord` 的 HashMap | `apply(Event)`（响应账户增/改密/删）、按 UserID 点查 | 
| BookProjection | 持有 `MemoryRiver<BookRecord>` 紧致本体、`object_id → slot_idx` 与 `ISBN → object_id` 两张 HashMap、以及 name/author/keyword 三张 MultiHashMap；空串不入二级索引；改 ISBN 不变 object_id | `apply(Event)`（响应建书/改信息含二级索引删旧插新/买/进货）、按 ISBN/ID/书名/作者/关键词查询、顺扫紧致本体实现全量 show | 
| FinanceProjection | 持有 `MemoryRiver<FinancePrefix>`；每笔交易追加累计收支 | `apply(Event)`（响应 BookBuy/BookImport）、查总笔数、O(1) 查全部或最近 Count 笔收支 | 
| ProjectionManager | 持有 EventLog 引用、Meta 文件与副本、三个投影实例；遵守“先写投影后落 Meta” | 启动初始化/版本校验；Sync-on-Borrow 按投影借出只读引用（借出前同步 `[offset, log.size())`）；预留快照重建入口 | 
| Session / SessionFrame | 易失内存栈，帧内存 `{user_id, selected_book_id}`（存稳定 object_id 防嵌套改 ISBN 失效）；不落盘 | 压栈、弹栈、读栈顶用户/选中书 ID、判用户是否在栈中、置选中书、清空栈（退出或快照 restore/merge） | 
| Auth | 持有 Session 与 ProjectionManager 引用 | 取当前权限（栈空返 {0}，否则借用 AccountProjection 读权限）、校验最低权限（不足抛业务异常） | 

**执行、交互与工具层（executor / cli / util）**

| 类 / 结构体 | 状态与不变量 | 对外契约 | 
|---|---|---| 
| Command / Result | 分别为合法指令与结构化执行结果的 `std::variant`；Command 保证已通过交互级校验 | cli 与 executor 的唯一边界数据契约 | 
| Parser | 无状态 | 单行文本 → 可选 Command（纯空格行空操作）；负责分词、引号/-flag=、字符集/长度/金额/重复参数/关键词校验，非法抛业务异常 | 
| Renderer | 无状态 | Result → 标准格式文本（`\t` 分隔、空行、两位小数、`+ 收入 - 支出`、自定报表）及 `Invalid\n` | 
| Executor | 持有 Session/Auth/ProjectionManager/EventLog 引用，无业务状态；按 user/book/report 分文件实现 | 统一入口 `execute(Command) -> Result`：鉴权与语义校验、构造完整 Event 追加 EventLog 或更新 Session，`show` 结果按 ISBN 升序排序 | 
| Money / 校验与异常 | 定点 int64 分；区分业务异常（转 Invalid）与内部存储异常 | 金额严格解析与两位小数格式化、定长串清零拷贝、字符集与关键词拆分校验 | 

## 7. 其他补充说明

- **错误传播**：业务失败抛统一业务异常（任何层抛出，主循环捕获输出
  Invalid\\n）；内部错误（IO 损坏等）用独立异常类型，不吞为 Invalid。
  快乐路径零开销，失败路径开销远小于 IO。
- **金额**：int64 分存储；解析（含非法输入拒绝）与两位小数格式化归 util。
- **质量保障**：doctest 单测（存储语义/金额解析/parser 边界）；
  ASan+UBSan 可选构建档；clang-format/clangd/clang-tidy 统一风格与静态检查；
  CI 编译+单测；公开数据本地评测（数据不进仓库）。
- **Bonus 扩展点**（主体不实现，快照方案待与助教确认）：
  - 快照：事件日志不可变 + offset 标记即快照；快照操作本身作为事件追加，
    保持"重放全日志 = 当前态"；restore 复用懒同步重建投影；
    merge 按对象三方合并（A 班），可利用复杂度豁免；
  - 容错：journal 即日志文件系统雏形，补幂等重放机制；
  - 缓存：文件读写层加 LRU，接口不变。

## 8. 方案对比与修订记录

### 8.1 已否决备选

| 备选 | 否决理由 | 
|---|---| 
| 块状链表作主存储 | 助教确认非强制；全局裂块/并块/空间回收复杂度不划算 | 
| B+ 树 | 实现难度高 | 
| 内存投影缓存 | 违反"禁止主体数据存内存" | 
| 有序磁盘结构 | 排序可在查询期完成，无必要 | 
| 写时双写（事件+投影同步更新） | 双写一致性负担；懒同步以单处落盘达成同等正确性 | 
| 独立记账体系 | 事件日志即账本，财务查询改用可重建的前缀和投影 | 
| 独立 State 转发层与拆分过细的域执行器类 | 徒增调用链层级；改由统一 Executor 直接协作 | 
| 单值拉链模拟多值索引 | 热键 delete 线性扫链易被卡；复用前置作业有序块链 MultiHashMap + 单文件线性探测 HashMap 兼顾性能与文件预算 | 

### 8.2 修订记录

| 日期 | 变更 | 原因 | 
|---|---|---| 
| 12.9 | 需求对齐标准要求（select/passwd/delete/Count 制财务等） | 标准下发 | 
| 12.12 | 写路径改懒同步；offset 统一入全局 meta（0-based `[0, offset)`）；存储层定案为紧致 `MemoryRiver<BookRecord>` + 单文件线性探测 `HashMap` + 复用三文件有序块链 `MultiHashMap`（共 16/20 文件）；新增财务前缀和投影；去掉 EventHeader::type、偏移列与冗余 State 层，统一单 Executor；补全 §6 契约级类设计 | 架构讨论定案 | 
