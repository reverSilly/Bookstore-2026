import { api } from "./api.js";
import {
  describeEvent,
  esc,
  formatCents,
  privilegeLabel,
  renderFinanceChart,
  renderKeywords,
} from "./render.js";

const state = {
  session: {
    current_user: "",
    current_privilege: 0,
    selected_id: null,
    selected_book: null,
    stack: [],
  },
  tab: "books", // books | accounts | reports
  authMode: "login", // login | register
  books: [],
  bookFilter: { field: "all", value: "" },
  financeCount: "",
  financeData: { empty: false, summary: { income: { cents: 0, formatted: "0.00" }, expense: { cents: 0, formatted: "0.00" } } },
  logs: [],
  reportTab: "finance", // finance | employee | log
  logFilterType: "ALL",
  logFilterOp: "",
  popoverOpen: false,
  drawerTab: "modify", // modify | import
};

const $ = (id) => document.getElementById(id);

function toast(message, type = "info") {
  const el = document.createElement("div");
  el.className = `toast ${type}`;
  el.textContent = message;
  $("toast-container").appendChild(el);
  setTimeout(() => el.remove(), 3400);
}

async function refreshSession() {
  const res = await api.getSession();
  state.session = res.session;
  const priv = state.session.current_privilege;
  if (priv === 0) {
    state.books = [];
    state.logs = [];
  } else {
    if (state.tab === "reports" && priv < 7) state.tab = "books";
    if (state.tab === "accounts" && priv < 1) state.tab = "books";
  }
}

async function refreshCurrentTab() {
  const priv = state.session.current_privilege;
  if (priv === 0) return;

  if (state.tab === "books") {
    const res = await api.listBooks(state.bookFilter.field, state.bookFilter.value);
    state.books = res.books;
  } else if (state.tab === "reports" && priv >= 7) {
    const [finRes, logRes] = await Promise.all([
      api.getFinance(state.financeCount),
      api.getLogs(),
    ]);
    state.financeData = finRes;
    state.logs = logRes.events;
  }
}

async function syncAll() {
  try {
    await refreshSession();
    await refreshCurrentTab();
  } catch (err) {
    toast(err.message, "error");
  }
  renderAll();
}

function renderTopbar() {
  const priv = state.session.current_privilege;
  const navEl = $("nav");

  if (priv === 0) {
    navEl.innerHTML = "";
  } else {
    const items = [{ id: "books", label: "图书" }];
    if (priv >= 1) items.push({ id: "accounts", label: "账户" });
    if (priv >= 7) items.push({ id: "reports", label: "财务与日志" });

    navEl.innerHTML = items
      .map(
        (it) =>
          `<button class="nav-item ${state.tab === it.id ? "active" : ""}" data-tab="${it.id}" type="button">${it.label}</button>`
      )
      .join("");
    navEl.querySelectorAll("[data-tab]").forEach((btn) => {
      btn.addEventListener("click", async () => {
        state.tab = btn.dataset.tab;
        await syncAll();
      });
    });
  }

  const selPill = $("selected-pill");
  if (priv >= 3 && state.session.selected_book) {
    const b = state.session.selected_book;
    selPill.classList.remove("hidden");
    selPill.innerHTML = `<span class="muted">选中</span><span class="mono">#${state.session.selected_id}</span><span class="mono">${esc(b.isbn)}</span>`;
    selPill.onclick = () => openManageDrawer("modify");
  } else {
    selPill.classList.add("hidden");
  }

  const sessBtn = $("session-btn");
  if (priv === 0) {
    sessBtn.innerHTML = `<span>Guest</span><span class="priv-badge">{0}</span>`;
  } else {
    sessBtn.innerHTML = `<span class="mono">${esc(state.session.current_user)}</span><span class="priv-badge">${privilegeLabel(priv)}</span>`;
  }
  sessBtn.setAttribute("aria-expanded", String(state.popoverOpen));
  renderPopover();
}

function renderPopover() {
  const pop = $("session-popover");
  if (!state.popoverOpen) {
    pop.classList.add("hidden");
    return;
  }
  pop.classList.remove("hidden");
  const stack = state.session.stack;
  const priv = state.session.current_privilege;

  const stackHtml = stack.length
    ? [...stack]
        .reverse()
        .map((frame, revIdx) => {
          const isTop = revIdx === 0;
          const depth = stack.length - 1 - revIdx;
          const selText =
            frame.selected_id !== null
              ? `selected: #${frame.selected_id} (${esc(frame.selected_book?.isbn || "")})`
              : "selected: none";
          return `
            <div class="stack-frame ${isTop ? "top" : ""}">
              <div>
                <div><span class="mono">${esc(frame.user)}</span> <span class="priv-badge">${privilegeLabel(frame.privilege)}</span> ${isTop ? '<span class="tag">当前</span>' : ""}</div>
                <div class="stack-frame-meta">frame[${depth}] &middot; ${selText}</div>
              </div>
            </div>`;
        })
        .join("")
    : `<div class="muted" style="font-size:13px;padding:4px 0;">登录栈为空 (Guest {0})</div>`;

  pop.innerHTML = `
    <div class="popover-title">Session 登录栈 (${stack.length})</div>
    <div class="stack-list">${stackHtml}</div>
    ${
      priv > 0
        ? `<div class="btn-row" style="margin-bottom:12px;">
             <button id="pop-logout" class="btn btn-sm" type="button" style="flex:1;">弹栈登出 (logout)</button>
             <button id="pop-clear" class="btn btn-sm btn-danger" type="button">清空栈</button>
           </div>`
        : ""
    }
    <div class="divider"></div>
    <div class="popover-title">压栈登录 (su)</div>
    <form id="pop-su-form" class="form-stack">
      <input name="userid" type="text" placeholder="UserID" required class="input-full" />
      <input name="password" type="password" placeholder="Password（高权限切低权限可留空）" class="input-full" />
      <button class="btn btn-primary btn-sm" type="submit">压栈切换</button>
    </form>
  `;

  pop.querySelector("#pop-logout")?.addEventListener("click", async () => {
    try {
      await api.logout();
      toast("已弹栈登出", "success");
      await syncAll();
    } catch (err) {
      toast(err.message, "error");
    }
  });

  pop.querySelector("#pop-clear")?.addEventListener("click", async () => {
    try {
      await api.clearSession();
      state.popoverOpen = false;
      toast("已清空登录栈", "success");
      await syncAll();
    } catch (err) {
      toast(err.message, "error");
    }
  });

  pop.querySelector("#pop-su-form")?.addEventListener("submit", async (e) => {
    e.preventDefault();
    const fd = new FormData(e.target);
    try {
      await api.su(fd.get("userid").trim(), fd.get("password"));
      state.popoverOpen = false;
      toast("登录成功", "success");
      await syncAll();
    } catch (err) {
      toast(err.message, "error");
    }
  });
}

function renderGuestView() {
  const isLogin = state.authMode === "login";
  $("app").innerHTML = `
    <div class="card auth-card">
      <div style="display:flex;justify-content:space-between;align-items:center;margin-bottom:18px;">
        <h2 style="margin:0;font-size:17px;">${isLogin ? "登录账户" : "注册顾客账户"}</h2>
        <div class="segmented">
          <button type="button" data-auth="login" class="${isLogin ? "active" : ""}">登录</button>
          <button type="button" data-auth="register" class="${!isLogin ? "active" : ""}">注册</button>
        </div>
      </div>
      ${
        isLogin
          ? `<form id="guest-login-form" class="form-stack">
               <div class="field">
                 <label>UserID</label>
                 <input name="userid" type="text" required autocomplete="username" placeholder="默认超级管理员: root" />
               </div>
               <div class="field">
                 <label>Password</label>
                 <input name="password" type="password" required autocomplete="current-password" placeholder="默认密码: sjtu" />
               </div>
               <button class="btn btn-primary" type="submit">登录 (su)</button>
             </form>`
          : `<form id="guest-reg-form" class="form-stack">
               <div class="field">
                 <label>UserID</label>
                 <input name="userid" type="text" required placeholder="字母、数字或下划线，最多 30 字符" />
               </div>
               <div class="field">
                 <label>Username</label>
                 <input name="username" type="text" required placeholder="可见 ASCII，最多 30 字符" />
               </div>
               <div class="field">
                 <label>Password</label>
                 <input name="password" type="password" required placeholder="字母、数字或下划线，最多 30 字符" />
               </div>
               <button class="btn btn-primary" type="submit">注册 {1} 账户 (register)</button>
             </form>`
      }
    </div>
  `;

  $("app").querySelectorAll("[data-auth]").forEach((btn) => {
    btn.addEventListener("click", () => {
      state.authMode = btn.dataset.auth;
      renderGuestView();
    });
  });

  $("app").querySelector("#guest-login-form")?.addEventListener("submit", async (e) => {
    e.preventDefault();
    const fd = new FormData(e.target);
    try {
      await api.su(fd.get("userid").trim(), fd.get("password"));
      state.tab = "books";
      toast("登录成功", "success");
      await syncAll();
    } catch (err) {
      toast(err.message, "error");
    }
  });

  $("app").querySelector("#guest-reg-form")?.addEventListener("submit", async (e) => {
    e.preventDefault();
    const fd = new FormData(e.target);
    try {
      await api.register(fd.get("userid").trim(), fd.get("password"), fd.get("username").trim());
      toast("注册成功，请登录", "success");
      state.authMode = "login";
      renderGuestView();
    } catch (err) {
      toast(err.message, "error");
    }
  });
}

function renderBooksView() {
  const priv = state.session.current_privilege;
  const rows = state.books.length
    ? state.books
        .map(
          (b) => `
        <tr>
          <td class="mono">${esc(b.isbn)}</td>
          <td>${b.name ? esc(b.name) : '<span class="muted">-</span>'}</td>
          <td>${b.author ? esc(b.author) : '<span class="muted">-</span>'}</td>
          <td>${renderKeywords(b.keyword)}</td>
          <td class="num">${esc(b.price.formatted)}</td>
          <td class="num">${b.stock}</td>
          <td style="text-align:right;white-space:nowrap;">
            <button class="btn btn-sm" data-buy="${esc(b.isbn)}" type="button">购买</button>
            ${
              priv >= 3
                ? `<button class="btn btn-sm" data-manage="${esc(b.isbn)}" type="button" style="margin-left:4px;">管理</button>`
                : ""
            }
          </td>
        </tr>`
        )
        .join("")
    : `<tr><td colspan="7" class="empty-state">暂无匹配图书</td></tr>`;

  $("app").innerHTML = `
    <div class="toolbar">
      <form id="book-search-form" class="search-bar">
        <select name="field" aria-label="检索字段">
          <option value="all" ${state.bookFilter.field === "all" ? "selected" : ""}>全部</option>
          <option value="isbn" ${state.bookFilter.field === "isbn" ? "selected" : ""}>ISBN</option>
          <option value="name" ${state.bookFilter.field === "name" ? "selected" : ""}>书名</option>
          <option value="author" ${state.bookFilter.field === "author" ? "selected" : ""}>作者</option>
          <option value="keyword" ${state.bookFilter.field === "keyword" ? "selected" : ""}>单个关键词</option>
        </select>
        <input name="value" type="text" value="${esc(state.bookFilter.value)}" placeholder="${state.bookFilter.field === "all" ? "显示全部图书" : "输入精确匹配值"}" ${state.bookFilter.field === "all" ? "disabled" : ""} style="flex:1;min-width:160px;" />
        <button class="btn" type="submit">检索</button>
      </form>
      ${
        priv >= 3
          ? `<button id="btn-select-isbn" class="btn btn-primary" type="button">+ 选中 / 新建 ISBN</button>`
          : ""
      }
    </div>

    <div class="table-wrap">
      <table>
        <thead>
          <tr>
            <th>ISBN</th>
            <th>书名</th>
            <th>作者</th>
            <th>关键词</th>
            <th class="num">单价</th>
            <th class="num">库存</th>
            <th style="text-align:right;">操作</th>
          </tr>
        </thead>
        <tbody>${rows}</tbody>
      </table>
    </div>
  `;

  const form = $("book-search-form");
  const fieldSel = form.querySelector('select[name="field"]');
  const valInput = form.querySelector('input[name="value"]');

  fieldSel.addEventListener("change", async () => {
    state.bookFilter.field = fieldSel.value;
    if (fieldSel.value === "all") {
      state.bookFilter.value = "";
      await syncAll();
    } else {
      valInput.disabled = false;
      valInput.placeholder = "输入精确匹配值";
      valInput.focus();
    }
  });

  form.addEventListener("submit", async (e) => {
    e.preventDefault();
    state.bookFilter.field = fieldSel.value;
    state.bookFilter.value = valInput.value.trim();
    await syncAll();
  });

  $("btn-select-isbn")?.addEventListener("click", () => openSelectModal());

  $("app").querySelectorAll("[data-buy]").forEach((btn) => {
    btn.addEventListener("click", () => {
      const book = state.books.find((b) => b.isbn === btn.dataset.buy);
      if (book) openBuyModal(book);
    });
  });

  $("app").querySelectorAll("[data-manage]").forEach((btn) => {
    btn.addEventListener("click", async () => {
      try {
        await api.selectBook(btn.dataset.manage);
        await refreshSession();
        renderTopbar();
        openManageDrawer("modify");
      } catch (err) {
        toast(err.message, "error");
      }
    });
  });
}

function renderAccountsView() {
  const priv = state.session.current_privilege;
  const canAdd = priv >= 3;
  const canDelete = priv >= 7;

  $("app").innerHTML = `
    <div class="page-header">
      <h2 class="page-title">账户操作</h2>
      <span class="muted" style="font-size:12px;">当前权限 ${privilegeLabel(priv)} &middot; 历史账户变更请在日志中查看</span>
    </div>
    <div class="grid-2">
      ${
        canAdd
          ? `<div class="card">
               <h3 style="margin:0 0 14px;font-size:15px;">创建账户 (useradd)</h3>
               <form id="form-useradd" class="form-stack">
                 <div class="field"><label>UserID</label><input name="userid" type="text" required /></div>
                 <div class="field"><label>Username</label><input name="username" type="text" required /></div>
                 <div class="field"><label>Password</label><input name="password" type="password" required /></div>
                 <div class="field">
                   <label>Privilege</label>
                   <select name="privilege">
                     <option value="1">1 - Customer</option>
                     ${priv >= 7 ? '<option value="3">3 - Staff</option>' : ""}
                   </select>
                 </div>
                 <button class="btn btn-primary" type="submit">创建账户</button>
               </form>
             </div>`
          : ""
      }

      <div class="card">
        <h3 style="margin:0 0 14px;font-size:15px;">修改密码 (passwd)</h3>
        <form id="form-passwd" class="form-stack">
          <div class="field">
            <label>目标 UserID</label>
            <input name="userid" type="text" value="${esc(state.session.current_user)}" required />
          </div>
          <div class="field">
            <label>当前密码 ${priv >= 7 ? "（{7} 可留空）" : ""}</label>
            <input name="current_password" type="password" ${priv >= 7 ? "" : "required"} />
          </div>
          <div class="field">
            <label>新密码</label>
            <input name="new_password" type="password" required />
          </div>
          <button class="btn btn-primary" type="submit">更新密码</button>
        </form>
      </div>

      ${
        canDelete
          ? `<div class="card">
               <h3 style="margin:0 0 14px;font-size:15px;">删除账户 (delete)</h3>
               <form id="form-delete-user" class="form-stack">
                 <div class="field">
                   <label>目标 UserID</label>
                   <input name="userid" type="text" required placeholder="不可删除登录栈中的账户" />
                 </div>
                 <button class="btn btn-danger" type="submit">删除账户</button>
               </form>
             </div>`
          : ""
      }
    </div>
  `;

  $("form-useradd")?.addEventListener("submit", async (e) => {
    e.preventDefault();
    const fd = new FormData(e.target);
    try {
      await api.useradd(
        fd.get("userid").trim(),
        fd.get("password"),
        Number(fd.get("privilege")),
        fd.get("username").trim()
      );
      e.target.reset();
      toast("账户已创建", "success");
    } catch (err) {
      toast(err.message, "error");
    }
  });

  $("form-passwd")?.addEventListener("submit", async (e) => {
    e.preventDefault();
    const fd = new FormData(e.target);
    try {
      await api.passwd(
        fd.get("userid").trim(),
        fd.get("current_password"),
        fd.get("new_password")
      );
      e.target.reset();
      toast("密码已修改", "success");
    } catch (err) {
      toast(err.message, "error");
    }
  });

  $("form-delete-user")?.addEventListener("submit", async (e) => {
    e.preventDefault();
    const fd = new FormData(e.target);
    const uid = fd.get("userid").trim();
    try {
      await api.deleteUser(uid);
      e.target.reset();
      toast(`已删除账户 ${uid}`, "success");
    } catch (err) {
      toast(err.message, "error");
    }
  });
}

function renderReportsView() {
  const fin = state.financeData;
  const incCents = fin.empty || !fin.summary ? 0 : fin.summary.income.cents;
  const expCents = fin.empty || !fin.summary ? 0 : fin.summary.expense.cents;
  const netCents = incCents - expCents;

  const stockEvents = state.logs.filter((ev) => ev.type === "BookStock");

  let bodyHtml = "";
  if (state.reportTab === "finance") {
    const rows = stockEvents.length
      ? [...stockEvents]
          .reverse()
          .map((ev) => {
            const p = ev.payload;
            const isIncome = p.delta_stock < 0;
            return `
              <tr>
                <td class="mono">#${ev.id}</td>
                <td class="mono">${esc(ev.operator_id || "-")}</td>
                <td class="mono">#${p.book_id}${p.current_isbn ? ` (${esc(p.current_isbn)})` : ""}</td>
                <td class="num">${p.delta_stock > 0 ? `+${p.delta_stock}` : p.delta_stock}</td>
                <td class="num">
                  <span class="tag ${isIncome ? "tag-income" : "tag-expense"} mono">
                    ${isIncome ? "+ " : "- "}${esc(p.amount.formatted)}
                  </span>
                </td>
              </tr>`;
          })
          .join("")
      : `<tr><td colspan="5" class="empty-state">暂无 BookStock 记录</td></tr>`;

    bodyHtml = `
      <div class="chart-box">${renderFinanceChart(stockEvents)}</div>
      <div class="table-wrap">
        <table>
          <thead>
            <tr>
              <th>Event ID</th>
              <th>Operator</th>
              <th>Book ID (Current ISBN)</th>
              <th class="num">delta_stock</th>
              <th class="num">amount</th>
            </tr>
          </thead>
          <tbody>${rows}</tbody>
        </table>
      </div>
    `;
  } else if (state.reportTab === "employee") {
    const byOp = new Map();
    for (const ev of state.logs) {
      const op = ev.operator_id || "(system)";
      if (!byOp.has(op)) {
        byOp.set(op, { op, total: 0, counts: {} });
      }
      const rec = byOp.get(op);
      rec.total += 1;
      rec.counts[ev.type] = (rec.counts[ev.type] || 0) + 1;
    }

    const summaryRows = [...byOp.values()].length
      ? [...byOp.values()]
          .sort((a, b) => b.total - a.total)
          .map((r) => {
            const breakdown = Object.entries(r.counts)
              .map(([k, v]) => `<span class="tag mono">${k}: ${v}</span>`)
              .join(" ");
            return `
              <tr>
                <td class="mono">${esc(r.op)}</td>
                <td class="num">${r.total}</td>
                <td><div class="kw-list">${breakdown}</div></td>
              </tr>`;
          })
          .join("")
      : `<tr><td colspan="3" class="empty-state">暂无操作记录</td></tr>`;

    bodyHtml = `
      <div class="table-wrap">
        <table>
          <thead>
            <tr>
              <th>operator_id</th>
              <th class="num">事件数</th>
              <th>事件类型分布</th>
            </tr>
          </thead>
          <tbody>${summaryRows}</tbody>
        </table>
      </div>
    `;
  } else {
    const types = [
      "ALL",
      "AccountCreate",
      "AccountModify",
      "AccountDelete",
      "BookCreate",
      "BookModify",
      "BookStock",
    ];
    const filtered = state.logs.filter((ev) => {
      if (state.logFilterType !== "ALL" && ev.type !== state.logFilterType) return false;
      if (state.logFilterOp && !(ev.operator_id || "").includes(state.logFilterOp)) return false;
      return true;
    });

    const rows = filtered.length
      ? [...filtered]
          .reverse()
          .map(
            (ev) => `
          <tr>
            <td class="mono">#${ev.id}</td>
            <td class="mono">${esc(ev.operator_id || "(system)")}</td>
            <td><span class="tag mono">${esc(ev.type)}</span></td>
            <td>${describeEvent(ev)}</td>
          </tr>`
          )
          .join("")
      : `<tr><td colspan="4" class="empty-state">无匹配事件</td></tr>`;

    bodyHtml = `
      <div class="toolbar">
        <div class="search-bar">
          <select id="log-type-filter">
            ${types
              .map(
                (t) =>
                  `<option value="${t}" ${state.logFilterType === t ? "selected" : ""}>${t === "ALL" ? "全部事件类型 (6)" : t}</option>`
              )
              .join("")}
          </select>
          <input id="log-op-filter" type="text" value="${esc(state.logFilterOp)}" placeholder="按 operator_id 筛选" />
        </div>
        <span class="muted" style="font-size:12px;">共 ${filtered.length} / ${state.logs.length} 条事件</span>
      </div>
      <div class="table-wrap">
        <table>
          <thead>
            <tr>
              <th>ID</th>
              <th>operator_id</th>
              <th>Event Type</th>
              <th>Payload</th>
            </tr>
          </thead>
          <tbody>${rows}</tbody>
        </table>
      </div>
    `;
  }

  $("app").innerHTML = `
    <div class="page-header">
      <h2 class="page-title">财务与审计日志</h2>
      <form id="finance-count-form" class="btn-row">
        <input name="count" type="number" min="0" value="${esc(state.financeCount)}" placeholder="最近 N 笔（留空为全部）" style="width:180px;" />
        <button class="btn" type="submit">查询 (show finance)</button>
      </form>
    </div>

    <div class="grid-3">
      <div class="metric-card">
        <div class="metric-label">收入 (Income)</div>
        <div class="metric-value income">${fin.empty ? "-" : `+ ${esc(fin.summary.income.formatted)}`}</div>
      </div>
      <div class="metric-card">
        <div class="metric-label">支出 (Expense)</div>
        <div class="metric-value expense">${fin.empty ? "-" : `- ${esc(fin.summary.expense.formatted)}`}</div>
      </div>
      <div class="metric-card">
        <div class="metric-label">净额 (Income - Expense)</div>
        <div class="metric-value">${fin.empty ? "-" : `${netCents >= 0 ? "+" : ""}${formatCents(netCents)}`}</div>
      </div>
    </div>

    <div class="toolbar">
      <div class="segmented">
        <button type="button" data-rtab="finance" class="${state.reportTab === "finance" ? "active" : ""}">财务报表 (report finance)</button>
        <button type="button" data-rtab="employee" class="${state.reportTab === "employee" ? "active" : ""}">员工汇总 (report employee)</button>
        <button type="button" data-rtab="log" class="${state.reportTab === "log" ? "active" : ""}">原始日志 (log)</button>
      </div>
    </div>

    ${bodyHtml}
  `;

  $("finance-count-form")?.addEventListener("submit", async (e) => {
    e.preventDefault();
    const raw = new FormData(e.target).get("count").trim();
    state.financeCount = raw;
    await syncAll();
  });

  $("app").querySelectorAll("[data-rtab]").forEach((btn) => {
    btn.addEventListener("click", () => {
      state.reportTab = btn.dataset.rtab;
      renderReportsView();
    });
  });

  $("log-type-filter")?.addEventListener("change", (e) => {
    state.logFilterType = e.target.value;
    renderReportsView();
  });

  $("log-op-filter")?.addEventListener("input", (e) => {
    state.logFilterOp = e.target.value.trim();
    renderReportsView();
  });
}

function closeOverlays() {
  $("drawer").classList.add("hidden");
  $("drawer-backdrop").classList.add("hidden");
  $("modal").classList.add("hidden");
  $("modal-backdrop").classList.add("hidden");
}

function openManageDrawer(tab = "modify") {
  const b = state.session.selected_book;
  if (!b) return;
  state.drawerTab = tab;

  $("drawer-backdrop").classList.remove("hidden");
  const drawer = $("drawer");
  drawer.classList.remove("hidden");

  drawer.innerHTML = `
    <div class="panel-header">
      <div>
        <h3>管理选中图书</h3>
        <div class="muted mono" style="font-size:12px;">book_id=#${state.session.selected_id} &middot; stock=${b.stock}</div>
      </div>
      <button id="drawer-close" class="btn btn-sm" type="button">关闭</button>
    </div>

    <div class="segmented">
      <button type="button" data-dtab="modify" class="${tab === "modify" ? "active" : ""}">编辑信息 (modify)</button>
      <button type="button" data-dtab="import" class="${tab === "import" ? "active" : ""}">图书进货 (import)</button>
    </div>

    ${
      tab === "modify"
        ? `<form id="form-modify-book" class="form-stack">
             <div class="field">
               <label>ISBN</label>
               <input name="isbn" type="text" value="${esc(b.isbn)}" />
               <span class="field-hint">未变更的字段不会提交，避免触发相同 ISBN 校验</span>
             </div>
             <div class="field">
               <label>书名 (BookName)</label>
               <input name="name" type="text" value="${esc(b.name)}" />
             </div>
             <div class="field">
               <label>作者 (Author)</label>
               <input name="author" type="text" value="${esc(b.author)}" />
             </div>
             <div class="field">
               <label>关键词 (Keyword，以 | 分隔且不可重复)</label>
               <input name="keyword" type="text" value="${esc(b.keyword)}" />
             </div>
             <div class="field">
               <label>单价 (Price)</label>
               <input name="price" type="text" value="${esc(b.price.formatted)}" />
             </div>
             <button class="btn btn-primary" type="submit">保存修改</button>
           </form>`
        : `<form id="form-import-book" class="form-stack">
             <div class="field">
               <label>进货数量 (Quantity)</label>
               <input name="quantity" type="number" min="1" required placeholder="正整数" />
             </div>
             <div class="field">
               <label>交易总额 (TotalCost)</label>
               <input name="total_cost" type="text" required placeholder="正数，最多两位小数，如 120.50" />
             </div>
             <button class="btn btn-primary" type="submit">确认进货</button>
           </form>`
    }
  `;

  drawer.querySelector("#drawer-close").addEventListener("click", closeOverlays);
  drawer.querySelectorAll("[data-dtab]").forEach((btn) => {
    btn.addEventListener("click", () => openManageDrawer(btn.dataset.dtab));
  });

  drawer.querySelector("#form-modify-book")?.addEventListener("submit", async (e) => {
    e.preventDefault();
    const fd = new FormData(e.target);
    const patch = {};
    const fields = [
      ["isbn", b.isbn],
      ["name", b.name],
      ["author", b.author],
      ["keyword", b.keyword],
      ["price", b.price.formatted],
    ];
    for (const [k, orig] of fields) {
      const val = fd.get(k).trim();
      if (val !== orig) patch[k] = val;
    }
    if (Object.keys(patch).length === 0) {
      toast("没有字段发生变更", "info");
      return;
    }
    try {
      await api.modifySelected(patch);
      toast("图书信息已更新", "success");
      await syncAll();
      openManageDrawer("modify");
    } catch (err) {
      toast(err.message, "error");
    }
  });

  drawer.querySelector("#form-import-book")?.addEventListener("submit", async (e) => {
    e.preventDefault();
    const fd = new FormData(e.target);
    try {
      await api.importBook(fd.get("quantity").trim(), fd.get("total_cost").trim());
      toast("进货成功", "success");
      await syncAll();
      openManageDrawer("import");
    } catch (err) {
      toast(err.message, "error");
    }
  });
}

function openSelectModal() {
  $("modal-backdrop").classList.remove("hidden");
  const modal = $("modal");
  modal.classList.remove("hidden");
  modal.innerHTML = `
    <div class="panel-header" style="margin-bottom:14px;">
      <h3>选中 / 新建图书 (select)</h3>
      <button id="modal-close" class="btn btn-sm" type="button">关闭</button>
    </div>
    <form id="form-select-isbn" class="form-stack">
      <div class="field">
        <label>ISBN</label>
        <input name="isbn" type="text" required placeholder="不存在时将自动创建仅含 ISBN 的新书" autofocus />
      </div>
      <button class="btn btn-primary" type="submit">选中并打开管理抽屉</button>
    </form>
  `;
  modal.querySelector("#modal-close").addEventListener("click", closeOverlays);
  modal.querySelector("#form-select-isbn").addEventListener("submit", async (e) => {
    e.preventDefault();
    const isbn = new FormData(e.target).get("isbn").trim();
    try {
      await api.selectBook(isbn);
      closeOverlays();
      toast(`已选中 ${isbn}`, "success");
      await syncAll();
      openManageDrawer("modify");
    } catch (err) {
      toast(err.message, "error");
    }
  });
}

function openBuyModal(book) {
  $("modal-backdrop").classList.remove("hidden");
  const modal = $("modal");
  modal.classList.remove("hidden");
  modal.innerHTML = `
    <div class="panel-header" style="margin-bottom:14px;">
      <h3>购买图书 (buy)</h3>
      <button id="modal-close" class="btn btn-sm" type="button">关闭</button>
    </div>
    <div style="margin-bottom:14px;font-size:13px;">
      <div><strong>${esc(book.name || book.isbn)}</strong></div>
      <div class="muted mono">ISBN: ${esc(book.isbn)} &middot; 单价: ${esc(book.price.formatted)} &middot; 库存: ${book.stock}</div>
    </div>
    <form id="form-buy-book" class="form-stack">
      <div class="field">
        <label>购买数量 (Quantity)</label>
        <input id="buy-qty" name="quantity" type="number" min="1" max="${Math.max(1, book.stock)}" value="1" required />
      </div>
      <div style="display:flex;justify-content:space-between;align-items:center;padding:8px 10px;background:var(--bg);border:1px solid var(--border);border-radius:6px;">
        <span class="muted">应付总额</span>
        <span id="buy-preview" class="mono" style="font-weight:600;">${esc(book.price.formatted)}</span>
      </div>
      <button class="btn btn-primary" type="submit">确认购买</button>
    </form>
  `;

  modal.querySelector("#modal-close").addEventListener("click", closeOverlays);
  const qtyInput = modal.querySelector("#buy-qty");
  const preview = modal.querySelector("#buy-preview");
  qtyInput.addEventListener("input", () => {
    const q = Math.max(0, parseInt(qtyInput.value, 10) || 0);
    preview.textContent = formatCents(book.price.cents * q);
  });

  modal.querySelector("#form-buy-book").addEventListener("submit", async (e) => {
    e.preventDefault();
    try {
      const res = await api.buyBook(book.isbn, qtyInput.value.trim());
      closeOverlays();
      toast(`购买成功，总金额 ${res.total.formatted}`, "success");
      await syncAll();
    } catch (err) {
      toast(err.message, "error");
    }
  });
}

function renderAll() {
  renderTopbar();
  if (state.session.current_privilege === 0) {
    renderGuestView();
  } else if (state.tab === "books") {
    renderBooksView();
  } else if (state.tab === "accounts") {
    renderAccountsView();
  } else if (state.tab === "reports") {
    renderReportsView();
  }
}

$("session-btn").addEventListener("click", (e) => {
  e.stopPropagation();
  state.popoverOpen = !state.popoverOpen;
  renderPopover();
});

document.addEventListener("click", (e) => {
  if (state.popoverOpen && !e.target.closest(".session-wrap")) {
    state.popoverOpen = false;
    renderPopover();
  }
});

$("drawer-backdrop").addEventListener("click", closeOverlays);
$("modal-backdrop").addEventListener("click", closeOverlays);
document.addEventListener("keydown", (e) => {
  if (e.key === "Escape") {
    state.popoverOpen = false;
    renderPopover();
    closeOverlays();
  }
});

syncAll();
