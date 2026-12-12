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

1. 打开存储文件，检查 header 的 magic；
2. 首次运行（无有效 magic）：初始化文件结构，创建店主账户 root / sjtu / {7}；
3. 再次运行：直接使用既有投影（header 中记录已应用事件位置 applied_offset）。

### 2.2 命令循环

```
读入一行（EOF 则退出）
→ 解析：分词、语法与字段合法性校验
→ 鉴权：读会话栈顶身份；经 state 读账户投影取权限
→ 域处理：业务校验（经 state 读投影）→ 通过后追加事件
→ 渲染：交互层按格式规则输出结果
```

- 任一步失败抛出业务异常，主循环捕获后统一输出 `Invalid\n`；
- 投影层在任何读操作前按需同步该投影
  （以各自 header 中的 applied_offset 补应用到日志尾，跳过无关事件）；
- 纯会话操作（logout/quit）与纯日志查询（show finance 等）不触发任何同步。

### 2.3 读写路径

- **写路径**：域处理校验通过后仅追加一条事件（一次落盘），即返回成功。
  域模块不负责、也不感知投影同步。
- **读路径**：经 state 读投影时，该投影先按需同步；历史查询直接读事件日志。
- 事件日志 append-only，永不截断、永不改写。

### 2.4 退出

quit / exit / EOF：清空登录栈（会话易失，无需落盘），正常终止。
投影允许落后于日志——下次启动由懒同步补齐，正确性不受影响。

## 3. 代码文件结构
```
Bookstore-2026/
├── include/
│   ├── schema/       记录与事件 POD 定义（header-only）
│   ├── storage/      MemoryRiver / FileHashMap（模板，header-only）
│   ├── log/          EventLog：事件追加 / 按序号读取
│   ├── projection/   AccountProjection / BookProjection / ProjectionManager
│   ├── state/        session / auth / user 状态
│   ├── executor/     user / book / report 域模块（无状态）
│   ├── cli/          parser（文本→Command）/ renderer（Result→文本）
│   └── util/         定点金额、字符集校验、异常类型
├── src/              与 include 对应的实现 + main.cpp
├── tests/            doctest 单元测试（vendor/doctest.h）
├── docs/             需求分析 / 总体设计
└── CMakeLists.txt    目标 code；sanitizer/测试为可选开关，默认关闭
```

schema 与 storage 为纯 POD / 模板，src/ 下无对应目录。

main 职责：组装各模块、驱动命令循环。
依赖方向单向：cli → executor → state → projection_manager →
projection → log → storage；schema 被各层引用，log 与 projection 无反向依赖。

## 4. 功能设计

| 模块 | 职责 |
|---|---|
| parser | 读入、分词、语法与字段校验，文本 → Command |
| renderer | Result/异常 → 文本，格式规则的唯一输出点（含 Invalid） |
| auth | 栈顶身份权限与指令所需权限比较 |
| user | 注册/登录/登出/改密/建户/删户 |
| book | 检索/购买/选择/修改/进货 |
| report | 财务查询、报表、员工报告、系统日志（事件日志的读方） |
| session | 登录栈（每帧 UserID + 选中图书），易失 |
| log | EventLog：事件追加（append → seq）、按序号读取、last_seq；MemoryRiver\<Event\> 之上的序号语义薄包装，不含投影/快照逻辑 |
| projection | 账户/图书/二级索引的磁盘哈希；懒同步 apply(event)，二级索引删旧插新 |
| projection_manager | 投影整体管理；快照/restore/merge 的解释与重建，快照元数据（SnapshotID、offset、父快照）由事件载荷承载，扫描日志即可重建 |
| util | 文件读写、定点金额、校验工具 |

协作纪律：

1. 域模块全部无状态、**无横向依赖**，读一律经 state 接口；
   鉴权通过后经 log 追加事件（唯一写点），写路径 append 即结束。
2. 域模块只认 Command、返回数据不返回字符串；失败抛业务异常，
   渲染归 renderer。此边界使 GUI 前端可整体替换 cli 层而不动主体（见 §7）。
3. log 与投影为**单向拉取**：log 不持有投影引用，不做通知或回调；
   投影经 state 被读取时，按自身 header 中的 applied_offset 拉取
   `(applied_offset, last_seq]` 逐条 apply，先写数据后写 offset。
4. 快照操作（CREATE/RESTORE/DELETE/MERGE）作为普通事件进入日志，
   log 对其内容无感知；解释与重建归 projection_manager。

功能结构图：

```mermaid
flowchart TD
    CLI[cli parser/renderer] --> EX[executor]
    EX --> AUTH[auth]
    EX --> U[user]
    EX --> B[book]
    EX --> R[report]
    AUTH --> ST[state]
    U --> ST
    B --> ST
    R --> ST
    U -. 追加事件 .-> J[log EventLog]
    B -. 追加事件 .-> J
    ST --> SESS[session 易失]
    ST --> PM[projection_manager 快照]
    PM --> P[projection 磁盘哈希]
    P -. 区间拉取 .-> J
    ST --> UTIL[util 文件/金额]
```

## 5. 数据库设计

### 5.1 存储方案与理由

**方案：event-sourcing + 磁盘哈希投影。**

- 事件日志为唯一事实源：append-only 定长事件文件，记录全部操作与交易；
- 投影为可重建的物化视图：账户、图书及书名/作者/关键词索引，全部磁盘哈希，
  无内存主存、无有序磁盘结构；
- 懒同步：写只追加事件；读投影前补应用未处理事件。每次写仅一处落盘，
  不存在双写一致性问题；崩溃后投影落后多少都可由日志补齐。

理由：

1. 日志/报表类需求（财务、员工报告、系统日志）天然是事件流的读取投影，
   无需额外记账体系；
2. 点查用哈希 O(1)，show 的 ISBN 升序在查询期对结果集排序完成
   （输出耗时远大于排序耗时，临时结果集不违反内存禁令）；
3. 为快照/容错 bonus 预留自然扩展点（见 §7）。

存储底座复用本人前置作业的 MemoryRiver（定长记录文件）与
FileHashMap（磁盘哈希多值映射），并按本项目契约改造（见 5.4）。

### 5.2 文件清单

| 逻辑库 | wrapper | 键 → 值 | 用途 | 物理文件数 |
|---|---|---|---|---|
| 事件日志 | MemoryRiver\<Event\> | — | append-only 唯一事实源 | 1 |
| 全局 meta | 定长 POD 单记录文件 | — | magic / version / 各投影 applied_offset 槽位 | 1 |
| 账户 | FileHashMap 单值 | UserID → AccountRecord | 账户点查 | 2 |
| 图书 | FileHashMap 单值 | ISBN → BookRecord | 点查 + 全量扫描；槽下标 = 稳定对象 ID | 2 |
| 书名索引 | FileHashMap 多值 | (书名, ID) | 按书名检索 | 2 |
| 作者索引 | FileHashMap 多值 | (作者, ID) | 按作者检索 | 2 |
| 关键词索引 | FileHashMap 多值 | (关键词, ID) | 按关键词检索（\| 拆分逐段插入） | 2 |
| **合计** | | | | **12** |

要点：

- 单值哈希 = bucket 文件 + 记录文件（V 直存）；多值 = 复合键单值（见 5.4），
  同样 2 文件，无独立块文件；
- 账户无独立 River：指令集无全用户扫描，点查足够；
- 图书无独立 River：无参数 show 的全表输出由记录文件顺序扫描承担，
  墓碑不复用槽位，槽下标即终身稳定的对象 ID；
- 快照元数据 0 文件：承载于事件载荷，manager 扫日志重建；
  manager 内存中的元数据表为日志的派生缓存（可重建、量小），与 session 同性质；
- 财务/日志类查询直接读事件日志，不产生额外文件；
- 槽数 = 记录文件字节数 / sizeof(记录)，不持久化计数；
- 预算 12 ≤ 20，余量 8：留给容错 last-seq 辅助文件、
  或快照方案与助教讨论后可能要求的独立元数据文件。

### 5.3 记录布局

通用纪律：全部记录 trivially copyable（static_assert 验证）；填充前 memset
保证字节确定；字符串 NUL 结尾，哈希与比较到 '\0' 为止；金额用 int64 存。
存储层在业务记录外包裹 {V, next, 有效标志} 成槽，属存储契约（见 5.4），
下表均为业务记录本体。

**AccountRecord**（账户哈希 V 直存，键 UserID 内嵌），sizeof = 94：

| 字段 | 类型 | 偏移 | 字节 | 说明 |
|---|---|---|---|---|
| user_id | char[31] | 0 | 31 | ≤30，字母数字下划线 |
| password | char[31] | 31 | 31 | 同上 |
| username | char[31] | 62 | 31 | ≤30，可见 ASCII |
| privilege | uint8 | 93 | 1 | {0,1,3,7} |

**BookRecord**（图书哈希 V 直存，键 ISBN 内嵌，槽下标 = 稳定对象 ID），
sizeof = 224（220 + 尾部对齐填充 4）：

| 字段 | 类型 | 偏移 | 字节 | 说明 |
|---|---|---|---|---|
| stock | int64 | 0 | 8 | 累计库存可超 2^31−1（输入约束是单次的） |
| price | int64 | 8 | 8 | 分 |
| isbn | char[21] | 16 | 21 | ≤20，可见 ASCII |
| name | char[61] | 37 | 61 | ≤60，无双引号 |
| author | char[61] | 98 | 61 | 同上 |
| keyword | char[61] | 159 | 61 | 整串存储，输出保持输入顺序；索引按 \| 拆分 |

**EventHeader**（公共头），sizeof = 80：

| 字段 | 类型 | 偏移 | 字节 | 说明 |
|---|---|---|---|---|
| seq | uint64 | 0 | 8 | 逻辑序号 = 日志槽下标 |
| object_id | int64 | 8 | 8 | 对象槽 ID；创建类事件即新分配槽 |
| type | uint8 | 16 | 1 | 操作类型枚举 |
| object_kind | uint8 | 17 | 1 | account / book / snapshot / none |
| operator | char[31] | 18 | 31 | 操作者 UserID（登录栈顶） |
| key | char[31] | 49 | 31 | 对象键文本；改键事件存**旧值** |

**Event 载荷**（std::variant，各成员定长 POD）：

| 类型 | 字段 | 字节 | 说明 |
|---|---|---|---|
| AccountCreate | password[31] + username[31] + privilege u8 | 63 | register/useradd/root 初始化共用 |
| AccountPasswd | new_password[31] | 31 | 旧密码是鉴权凭据非状态，不落盘 |
| AccountDelete | 空 | 1 | 键在公共头 |
| BookCreate | 空 | 1 | select 建 stub，ISBN 在公共头，余字段默认 0/空 |
| BookModify | price i64 + mask u8 + isbn[21] + name[61] + author[61] + keyword[61] | 216 | 绝对值；mask 标记本次改了哪些字段，未置位字段忽略；新 ISBN 在载荷、旧 ISBN 在公共头 key |
| BookBuy | quantity i64 + amount i64 | 16 | 差量；amount = 购买时 price×quantity，后续改价不影响财务历史 |
| BookImport | quantity i64 + total_cost i64 | 16 | 差量 |
| SnapshotCreate | snapshot_id u64 + parent_id u64 | 16 | offset = 本事件 seq，不另存 |
| SnapshotRestore / Delete | snapshot_id u64 | 8 | 预留 |
| SnapshotMerge | left_id u64 + right_id u64 | 16 | 预留（A 班） |

Event = 公共头 + variant，当前约 304 字节（variant 尺寸随实现定，
static_assert 锁定各 POD 尺寸与 trivially copyable；Event 整体尺寸纳入
meta 的 version 检查）。1e5 事件约 30 MB，为运行时文件，不入仓库。

**Meta**（全局单记录文件），sizeof = 64：

| 字段 | 类型 | 偏移 | 字节 | 说明 |
|---|---|---|---|---|
| magic | uint64 | 0 | 8 | 初始化判定 |
| version | u32 | 8 | 4 | 存储格式版本（含记录尺寸） |
| hash_version | u32 | 12 | 4 | 哈希算法标识（FNV-1a） |
| account_offset | uint64 | 16 | 8 | 账户投影 applied_offset |
| book_offset | uint64 | 24 | 8 | 图书投影 applied_offset |
| reserved | uint64[4] | 32 | 32 | 容错/快照扩展预留 |

决策点（显式记录，默认值已定）：

- **中文字段宽度**：默认不做中文 bonus，name/author/keyword 按 61 字节；
  若做，三字段改 char[241]（60 字符 × UTF-8 最多 4 字节 + NUL），
  BookRecord/BookModify 尺寸联动，version 递增。实现前定夺，避免改磁盘格式。
- **会话类事件**：su/logout/选中态易失，不产生事件；report employee/log
  bonus 的"谁干了什么"由既有事件的 operator + type 满足。若需登录历史，
  增补会话事件类型（投影对其 no-op），不影响现有格式。

### 5.4 索引与哈希语义

存储层改造清单（相对前置作业）：

1. **单值/多值拆分**：单值 = bucket + 记录两文件，V 直存于记录，
   冲突链用记录内 next 下标；寻址保持 index*sizeof(T)，存储层无 header；
2. **多值基于单值**：复合键 (K, ID)，哈希只算 K，相等比较 (K, ID)；
   同 K 记录天然同桶链，删旧插新即精确的单值 insert/erase；
   原块文件与裂块/有序块逻辑退役；
3. **key 删除**：链上精确摘除 + 墓碑标记；删除后同名可重建；
4. **全量扫描**：顺序读记录文件、跳过墓碑，O(槽数)。

语义契约：

- 存在 = 键存在且记录有效；桶数按数据量上界（1e5）预留 65537，不扩容；
- 墓碑不复用槽位：保证对象 ID 终身稳定（快照 merge 依赖）；
  空间不回收为已知限制，列为后续优化；
- 同 K 长链的检索/删除为 O(链长)，1e5 规模可接受（原块方案同病）；
- 二级索引删旧插新由投影层统一负责，业务模块不手工维护索引；
- 存储层对事件/版本语义零感知：magic / version / applied_offset 归全局
  meta 文件（projection_manager 所有），初始化判定由 meta 的 magic 负责；
- 写序纪律见 5.5：先写投影数据文件，后更新 meta 中该投影的 offset 槽。

### 5.5 一致性

- **每投影独立 offset**：各投影文件 header 记录自己的 applied_offset，
  独立推进；同步只补应用该投影相关的未处理事件，无关类型跳过。
- **按需同步**：由 state 的投影读接口触发（含鉴权读账户、业务校验读图书），
  同步粒度为单个投影；纯会话操作与纯日志查询不触发同步。
- **写序纪律**：
  - 写路径：事件追加落盘后才返回成功——事件是事实，先于一切；
  - 同步时：先写投影数据记录，后更新该投影 header 的 applied_offset。
    崩溃时宁可 offset 落后（下次同步补齐），不可超前（丢事件）。
- 正常退出允许各投影落后于日志，下次启动后的首次读触发补齐，正确性不受影响。
- 已知限制：同步中途崩溃后，重放会重复应用非幂等事件（如扣库存）。
  主体不处理（OJ 正常关闭程序）；容错 bonus 以逐事件落 offset 或
  记录级 last-seq 解决（见 §7）。
- buy 库存不足按失败处理（标准未明示，暂且按 Invalid处理）。

## 6. 类 / 结构体设计


## 7. 其他补充说明

- **错误传播**：业务失败抛统一业务异常（任何层抛出，主循环捕获输出
  Invalid\n）；内部错误（IO 损坏等）用独立异常类型，不吞为 Invalid。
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
| 块状链表作主存储 | 助教确认非强制；裂块/并块/空间回收复杂度不划算 |
| B+ 树 | 实现难度高 |
| 内存投影缓存 | 违反"禁止主体数据存内存" |
| 有序磁盘结构 | 排序可在查询期完成，无必要 |
| 写时双写（事件+投影同步更新） | 双写一致性负担；懒同步以单处落盘达成同等正确性 |
| 独立记账体系 | 事件日志即账本，历史查询直接读日志 |

### 8.2 修订记录

| 日期 | 变更 | 原因 |
|---|---|---|
| 12.9 | 需求对齐标准要求（select/passwd/delete/Count 制财务等） | 标准下发 |
| 12.12 | 写路径改懒同步；offset 入文件 header；Event 用 variant | 架构讨论定案 |