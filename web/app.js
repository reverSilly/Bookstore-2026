const state = {
  session: {
    stack: [],
    current: { user: "", privilege: 0, selected_book_id: null, selected_book: null },
  },
  tab: "books",
  authMode: "login",
  bookFilter: { field: "all", value: "" },
  books: [],
  finance: { count: "", empty: false, income: "0.00", income_cents: 0, expense: "0.00", expense_cents: 0 },
  logs: { events: [], books_by_id: {} },
  reportTab: "finance",
  logFilterType: "all",
  logFilterOp: "",
  drawerTab: "modify",
  popoverOpen: false,
};

const $ = (id) => document.getElementById(id);

function esc(value) {
  return String(value ?? "")
    .replaceAll("&", "&amp;")
    .replaceAll("<", "&lt;")
    .replaceAll(">", "&gt;")
    .replaceAll('"', "&quot;")
    .replaceAll("'", "&#39;");
}

function formatCents(cents) {
  const n = Number(cents || 0);
  const sign = n < 0 ? "-" : "";
  const abs = Math.abs(Math.trunc(n));
  return `${sign}${Math.floor(abs / 100)}.${String(abs % 100).padStart(2, "0")}`;
}

function toast(msg, isError = false) {
  const el = document.createElement("div");
  el.className = `toast${isError ? " error" : ""}`;
  el.textContent = msg;
  $("toast-stack").appendChild(el);
  setTimeout(() => el.remove(), 3200);
}

async function api(path, options = {}) {
  const init = {
    method: options.method || "GET",
    headers: { "Content-Type": "application/json" },
  };
  if (options.body !== undefined) {
    init.body = JSON.stringify(options.body);
  }
  const res = await fetch(path, init);
  let data;
  try {
    data = await res.json();
  } catch {
    throw new Error(`HTTP ${res.status}`);
  }
  if (!res.ok || data.ok === false) {
    throw new Error(data.error || `Request failed (${res.status})`);
  }
  return data;
}

async function refreshSession() {
  const data = await api("/api/session");
  state.session = { stack: data.stack, current: data.current };
  const priv = state.session.current.privilege;
  if (priv === 0) {
    closeDrawer();
  } else if (state.tab === "accounts" && priv < 3) {
    state.tab = "books";
  } else if (state.tab === "reports" && priv < 7) {
    state.tab = "books";
  }
}

async function refreshBooks() {
  if (state.session.current.privilege < 1) {
    state.books = [];
    return;
  }
  const params = new URLSearchParams();
  params.set("field", state.bookFilter.field);
  if (state.bookFilter.field !== "all") {
    params.set("value", state.bookFilter.value);
  }
  const data = await api(`/api/books?${params.toString()}`);
  state.books = data.books || [];
}

async function refreshReportsData() {
  if (state.session.current.privilege < 7) return;
  const q = state.finance.count !== "" ? `?count=${encodeURIComponent(state.finance.count)}` : "";
  const [fin, logs] = await Promise.all([api(`/api/finance${q}`), api("/api/logs")]);
  state.finance = {
    count: state.finance.count,
    empty: Boolean(fin.empty),
    income: fin.income,
    income_cents: fin.income_cents || 0,
    expense: fin.expense,
    expense_cents: fin.expense_cents || 0,
  };
  state.logs = {
    events: logs.events || [],
    books_by_id: logs.books_by_id || {},
  };
}

async function syncAndRender() {
  try {
    await refreshSession();
    if (state.session.current.privilege >= 1 && state.tab === "books") {
      await refreshBooks();
    } else if (state.session.current.privilege >= 7 && state.tab === "reports") {
      await refreshReportsData();
    }
  } catch (err) {
    toast(err.message, true);
  }
  render();
}

/* ---------- Topbar & Session Popover ---------- */

function renderTopbar() {
  const { current, stack } = state.session;
  const priv = current.privilege;

  const nav = $("main-nav");
  if (priv === 0) {
    nav.innerHTML = "";
  } else {
    const tabs = [{ id: "books", label: "图书", min: 1 }];
    if (priv >= 3) tabs.push({ id: "accounts", label: "账户", min: 3 });
    if (priv >= 7) tabs.push({ id: "reports", label: "报表与日志", min: 7 });
    nav.innerHTML = tabs
      .map(
        (t) =>
          `<button class="nav-btn${state.tab === t.id ? " active" : ""}" data-tab="${t.id}" type="button">${t.label}</button>`
      )
      .join("");
    nav.querySelectorAll("[data-tab]").forEach((btn) => {
      btn.addEventListener("click", async () => {
        state.tab = btn.dataset.tab;
        state.popoverOpen = false;
        await syncAndRender();
      });
    });
  }

  const selPill = $("selected-pill");
  if (priv >= 3 && current.selected_book_id !== null) {
    const isbn = current.selected_book ? current.selected_book.isbn : `#${current.selected_book_id}`;
    selPill.textContent = `已选中: ${isbn}`;
    selPill.classList.remove("hidden");
  } else {
    selPill.classList.add("hidden");
  }

  const userBtn = $("user-btn");
  if (priv === 0) {
    userBtn.innerHTML = `<span>Guest</span><span class="priv-badge">{0}</span>`;
  } else {
    const depth = stack.length > 1 ? ` · ${stack.length}` : "";
    userBtn.innerHTML = `<span class="mono">${esc(current.user)}</span><span class="priv-badge">{${priv}}${depth}</span>`;
  }

  renderPopover();
}

function renderPopover() {
  const pop = $("session-popover");
  if (!state.popoverOpen) {
    pop.classList.add("hidden");
    return;
  }
  pop.classList.remove("hidden");

  const { stack, current } = state.session;
  const stackHtml =
    stack.length === 0
      ? `<div class="muted" style="font-size:12px;">当前登录栈为空 ({0})</div>`
      : [...stack]
          .reverse()
          .map((frame, idx) => {
            const isTop = idx === 0;
            const selText =
              frame.selected_book_id !== null
                ? `selected #${frame.selected_book_id}${frame.selected_book ? ` (${esc(frame.selected_book.isbn)})` : ""}`
                : "selected: none";
            return `
              <div class="stack-item${isTop ? " top" : ""}">
                <div class="stack-item-head">
                  <span class="mono" style="font-weight:500;">${esc(frame.user)}</span>
                  <span class="priv-badge">{${frame.privilege}}${isTop ? " TOP" : ""}</span>
                </div>
                <div class="muted mono" style="font-size:11px;">${selText}</div>
              </div>
            `;
          })
          .join("");

  pop.innerHTML = `
    <div class="popover-section">
      <div class="popover-title">登录栈 (Session::stack)</div>
      <div class="stack-list">${stackHtml}</div>
    </div>
    <div class="popover-section">
      <div class="popover-title">压栈登录 (su)</div>
      <form class="form-stack" id="pop-su-form" style="gap:8px;">
        <input type="text" name="userid" placeholder="UserID" required />
        <input type="password" name="password" placeholder="Password (高权限切低权限可留空)" />
        <button class="btn btn-primary btn-sm" type="submit">su 压栈</button>
      </form>
    </div>
    ${
      current.privilege >= 1
        ? `<div class="popover-section row-between">
            <button class="btn btn-sm" id="pop-passwd-btn" type="button">修改密码</button>
            <button class="btn btn-danger btn-sm" id="pop-logout-btn" type="button">logout 弹栈</button>
          </div>`
        : ""
    }
  `;

  $("pop-su-form").addEventListener("submit", async (e) => {
    e.preventDefault();
    const fd = new FormData(e.target);
    try {
      await api("/api/session/su", {
        method: "POST",
        body: { userid: fd.get("userid").trim(), password: fd.get("password") },
      });
      state.popoverOpen = false;
      toast("登录成功");
      await syncAndRender();
    } catch (err) {
      toast(err.message, true);
    }
  });

  if (current.privilege >= 1) {
    $("pop-logout-btn").addEventListener("click", async () => {
      try {
        await api("/api/session/logout", { method: "POST" });
        state.popoverOpen = false;
        toast("已退出当前栈顶账户");
        await syncAndRender();
      } catch (err) {
        toast(err.message, true);
      }
    });
    $("pop-passwd-btn").addEventListener("click", () => {
      state.popoverOpen = false;
      renderPopover();
      openPasswdModal(current.user);
    });
  }
}

/* ---------- Views ---------- */

function renderAuthView() {
  const isLogin = state.authMode === "login";
  $("app").innerHTML = `
    <div class="auth-wrap">
      <div class="card">
        <div class="row-between" style="margin-bottom:16px;">
          <div>
            <h1 class="card-title">${isLogin ? "登录书店系统" : "注册顾客账户"}</h1>
            <p class="card-desc" style="margin-bottom:0;">${isLogin ? "默认超级管理员 root / sjtu" : "注册权限为 {1} 的新账户"}</p>
          </div>
          <div class="segmented">
            <button type="button" class="${isLogin ? "active" : ""}" data-auth="login">登录</button>
            <button type="button" class="${!isLogin ? "active" : ""}" data-auth="register">注册</button>
          </div>
        </div>
        ${
          isLogin
            ? `<form class="form-stack" id="login-form">
                <div class="field">
                  <label>UserID</label>
                  <input type="text" name="userid" autocomplete="username" required />
                </div>
                <div class="field">
                  <label>Password</label>
                  <input type="password" name="password" autocomplete="current-password" required />
                </div>
                <button class="btn btn-primary" type="submit">su 登录</button>
              </form>`
            : `<form class="form-stack" id="register-form">
                <div class="field">
                  <label>UserID (字母 / 数字 / 下划线，最多 30 位)</label>
                  <input type="text" name="userid" required />
                </div>
                <div class="field">
                  <label>Password</label>
                  <input type="password" name="password" required />
                </div>
                <div class="field">
                  <label>Username</label>
                  <input type="text" name="username" required />
                </div>
                <button class="btn btn-primary" type="submit">register 注册</button>
              </form>`
        }
      </div>
    </div>
  `;

  document.querySelectorAll("[data-auth]").forEach((btn) => {
    btn.addEventListener("click", () => {
      state.authMode = btn.dataset.auth;
      render();
    });
  });

  if (isLogin) {
    $("login-form").addEventListener("submit", async (e) => {
      e.preventDefault();
      const fd = new FormData(e.target);
      try {
        await api("/api/session/su", {
          method: "POST",
          body: { userid: fd.get("userid").trim(), password: fd.get("password") },
        });
        toast("登录成功");
        await syncAndRender();
      } catch (err) {
        toast(err.message, true);
      }
    });
  } else {
    $("register-form").addEventListener("submit", async (e) => {
      e.preventDefault();
      const fd = new FormData(e.target);
      try {
        await api("/api/accounts/register", {
          method: "POST",
          body: {
            userid: fd.get("userid").trim(),
            password: fd.get("password"),
            username: fd.get("username"),
          },
        });
        toast("注册成功，请登录");
        state.authMode = "login";
        render();
      } catch (err) {
        toast(err.message, true);
      }
    });
  }
}

function renderBooksView() {
  const priv = state.session.current.privilege;
  const rows =
    state.books.length === 0
      ? `<tr><td colspan="7" class="empty-state">无符合条件的图书记录</td></tr>`
      : state.books
          .map((b) => {
            const kws = b.keyword
              ? b.keyword
                  .split("|")
                  .map((k) => `<span class="kw">${esc(k)}</span>`)
                  .join("")
              : `<span class="muted">-</span>`;
            return `
              <tr>
                <td class="mono">${esc(b.isbn)}</td>
                <td>${esc(b.name) || '<span class="muted">-</span>'}</td>
                <td>${esc(b.author) || '<span class="muted">-</span>'}</td>
                <td><div class="kw-list">${kws}</div></td>
                <td class="right mono">${esc(b.price)}</td>
                <td class="right mono">${b.stock}</td>
                <td class="right">
                  <div class="row" style="justify-content:flex-end;gap:6px;">
                    <button class="btn btn-sm" data-buy="${esc(b.isbn)}" type="button">购买</button>
                    ${
                      priv >= 3
                        ? `<button class="btn btn-sm" data-manage="${esc(b.isbn)}" type="button">管理</button>`
                        : ""
                    }
                  </div>
                </td>
              </tr>
            `;
          })
          .join("");

  $("app").innerHTML = `
    <div class="toolbar">
      <form class="search-group" id="book-search-form">
        <select name="field" id="search-field">
          <option value="all"${state.bookFilter.field === "all" ? " selected" : ""}>全部</option>
          <option value="isbn"${state.bookFilter.field === "isbn" ? " selected" : ""}>ISBN</option>
          <option value="name"${state.bookFilter.field === "name" ? " selected" : ""}>书名</option>
          <option value="author"${state.bookFilter.field === "author" ? " selected" : ""}>作者</option>
          <option value="keyword"${state.bookFilter.field === "keyword" ? " selected" : ""}>关键词</option>
        </select>
        <input
          type="text"
          name="value"
          id="search-value"
          value="${esc(state.bookFilter.value)}"
          placeholder="${state.bookFilter.field === "all" ? "显示全部图书" : "输入精确匹配值"}"
          ${state.bookFilter.field === "all" ? "disabled" : ""}
        />
        <button class="btn" type="submit">检索</button>
      </form>
      ${
        priv >= 3
          ? `<button class="btn btn-primary" id="select-isbn-btn" type="button">+ select ISBN</button>`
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
            <th class="right">单价</th>
            <th class="right">库存</th>
            <th class="right">操作</th>
          </tr>
        </thead>
        <tbody>${rows}</tbody>
      </table>
    </div>
  `;

  $("search-field").addEventListener("change", async (e) => {
    state.bookFilter.field = e.target.value;
    if (state.bookFilter.field === "all") {
      state.bookFilter.value = "";
      await syncAndRender();
    } else {
      render();
      $("search-value").focus();
    }
  });

  $("book-search-form").addEventListener("submit", async (e) => {
    e.preventDefault();
    state.bookFilter.field = $("search-field").value;
    state.bookFilter.value = $("search-value").value;
    await syncAndRender();
  });

  if (priv >= 3) {
    $("select-isbn-btn").addEventListener("click", () => openSelectIsbnModal());
  }

  document.querySelectorAll("[data-buy]").forEach((btn) => {
    btn.addEventListener("click", () => {
      const book = state.books.find((x) => x.isbn === btn.dataset.buy);
      if (book) openBuyModal(book);
    });
  });

  document.querySelectorAll("[data-manage]").forEach((btn) => {
    btn.addEventListener("click", async () => {
      try {
        await api("/api/books/select", { method: "POST", body: { isbn: btn.dataset.manage } });
        await refreshSession();
        state.drawerTab = "modify";
        renderTopbar();
        openBookDrawer();
      } catch (err) {
        toast(err.message, true);
      }
    });
  });
}

function renderAccountsView() {
  const priv = state.session.current.privilege;
  const privOptions =
    priv >= 7
      ? `<option value="1">1 (Customer)</option><option value="3">3 (Staff)</option>`
      : `<option value="1">1 (Customer)</option>`;

  $("app").innerHTML = `
    <div class="grid-2">
      <div class="card">
        <h2 class="card-title">创建账户 (useradd)</h2>
        <p class="card-desc">只能创建权限严格低于当前登录账户 ({${priv}}) 的账户。</p>
        <form class="form-stack" id="useradd-form">
          <div class="field">
            <label>UserID</label>
            <input type="text" name="userid" required />
          </div>
          <div class="field">
            <label>Password</label>
            <input type="password" name="password" required />
          </div>
          <div class="field">
            <label>Username</label>
            <input type="text" name="username" required />
          </div>
          <div class="field">
            <label>Privilege</label>
            <select name="privilege">${privOptions}</select>
          </div>
          <button class="btn btn-primary" type="submit">创建账户</button>
        </form>
      </div>

      <div class="form-stack" style="gap:16px;">
        <div class="card">
          <h2 class="card-title">修改密码 (passwd)</h2>
          <p class="card-desc">${priv >= 7 ? "当前为 {7} 权限，可省略 CurrentPassword。" : "需要验证 CurrentPassword。"}</p>
          <form class="form-stack" id="passwd-form">
            <div class="field">
              <label>UserID</label>
              <input type="text" name="userid" required />
            </div>
            <div class="field">
              <label>CurrentPassword${priv >= 7 ? " (可选)" : ""}</label>
              <input type="password" name="current_password" ${priv >= 7 ? "" : "required"} />
            </div>
            <div class="field">
              <label>NewPassword</label>
              <input type="password" name="new_password" required />
            </div>
            <button class="btn" type="submit">更新密码</button>
          </form>
        </div>

        ${
          priv >= 7
            ? `<div class="card">
                <h2 class="card-title">删除账户 (delete)</h2>
                <p class="card-desc">仅 {7} 可用，且目标账户不能位于当前登录栈中。</p>
                <form class="row" id="delete-user-form">
                  <input type="text" name="userid" placeholder="UserID" required />
                  <button class="btn btn-danger" type="submit">删除</button>
                </form>
              </div>`
            : ""
        }
      </div>
    </div>
  `;

  $("useradd-form").addEventListener("submit", async (e) => {
    e.preventDefault();
    const fd = new FormData(e.target);
    try {
      await api("/api/accounts", {
        method: "POST",
        body: {
          userid: fd.get("userid").trim(),
          password: fd.get("password"),
          username: fd.get("username"),
          privilege: Number(fd.get("privilege")),
        },
      });
      e.target.reset();
      toast("账户已创建");
    } catch (err) {
      toast(err.message, true);
    }
  });

  $("passwd-form").addEventListener("submit", async (e) => {
    e.preventDefault();
    const fd = new FormData(e.target);
    try {
      await api("/api/accounts/passwd", {
        method: "PUT",
        body: {
          userid: fd.get("userid").trim(),
          current_password: fd.get("current_password"),
          new_password: fd.get("new_password"),
        },
      });
      e.target.reset();
      toast("密码已修改");
    } catch (err) {
      toast(err.message, true);
    }
  });

  if (priv >= 7) {
    $("delete-user-form").addEventListener("submit", async (e) => {
      e.preventDefault();
      const fd = new FormData(e.target);
      const uid = fd.get("userid").trim();
      try {
        await api(`/api/accounts/${encodeURIComponent(uid)}`, { method: "DELETE" });
        e.target.reset();
        toast(`已删除账户 ${uid}`);
      } catch (err) {
        toast(err.message, true);
      }
    });
  }
}

function buildFinanceChartSvg(stockEvents) {
  if (stockEvents.length === 0) {
    return `<div class="empty-state" style="padding:24px;">暂无 BookStock 交易事件</div>`;
  }
  const w = 880;
  const h = 170;
  const padL = 56;
  const padR = 16;
  const padT = 16;
  const padB = 26;
  const plotW = w - padL - padR;
  const plotH = h - padT - padB;

  let inc = 0;
  let exp = 0;
  const points = [{ label: "#0", inc: 0, exp: 0 }];
  for (const ev of stockEvents) {
    if (ev.payload.delta_stock < 0) inc += ev.payload.amount_cents;
    else if (ev.payload.delta_stock > 0) exp += ev.payload.amount_cents;
    points.push({ label: `#${ev.id}`, inc, exp });
  }

  const maxVal = Math.max(100, ...points.map((p) => Math.max(p.inc, p.exp)));
  const xOf = (i) => padL + (points.length === 1 ? 0 : (i / (points.length - 1)) * plotW);
  const yOf = (v) => padT + plotH - (v / maxVal) * plotH;

  const incPath = points.map((p, i) => `${i === 0 ? "M" : "L"}${xOf(i).toFixed(1)},${yOf(p.inc).toFixed(1)}`).join(" ");
  const expPath = points.map((p, i) => `${i === 0 ? "M" : "L"}${xOf(i).toFixed(1)},${yOf(p.exp).toFixed(1)}`).join(" ");

  const midVal = Math.round(maxVal / 2);
  const lastLabel = points[points.length - 1].label;

  return `
    <svg class="chart-svg" viewBox="0 0 ${w} ${h}" preserveAspectRatio="none">
      <line x1="${padL}" y1="${padT}" x2="${w - padR}" y2="${padT}" stroke="#f3f4f6" />
      <line x1="${padL}" y1="${yOf(midVal)}" x2="${w - padR}" y2="${yOf(midVal)}" stroke="#f3f4f6" />
      <line x1="${padL}" y1="${padT + plotH}" x2="${w - padR}" y2="${padT + plotH}" stroke="#e5e7eb" />
      <text x="${padL - 8}" y="${padT + 4}" text-anchor="end" font-size="11" fill="#9ca3af">${formatCents(maxVal)}</text>
      <text x="${padL - 8}" y="${yOf(midVal) + 4}" text-anchor="end" font-size="11" fill="#9ca3af">${formatCents(midVal)}</text>
      <text x="${padL - 8}" y="${padT + plotH + 4}" text-anchor="end" font-size="11" fill="#9ca3af">0.00</text>
      <text x="${padL}" y="${h - 6}" text-anchor="start" font-size="11" fill="#9ca3af">#0</text>
      <text x="${w - padR}" y="${h - 6}" text-anchor="end" font-size="11" fill="#9ca3af">${esc(lastLabel)}</text>
      <path d="${incPath}" fill="none" stroke="#15803d" stroke-width="2" />
      <path d="${expPath}" fill="none" stroke="#b91c1c" stroke-width="2" />
    </svg>
  `;
}

function formatEventDetail(ev, booksById) {
  const p = ev.payload;
  const bookRef = (bid) => {
    const b = booksById[String(bid)];
    return b ? `#${bid} (${esc(b.isbn)})` : `#${bid}`;
  };

  switch (ev.type) {
    case "AccountCreate":
      return `userid=${esc(p.account.userid)}, username=${esc(p.account.username)}, privilege={${p.account.privilege}}`;
    case "AccountModify": {
      const parts = [`userid=${esc(p.after.userid)}`];
      if (p.before.username !== p.after.username)
        parts.push(`username: ${esc(p.before.username)} -> ${esc(p.after.username)}`);
      if (p.before.privilege !== p.after.privilege)
        parts.push(`privilege: {${p.before.privilege}} -> {${p.after.privilege}}`);
      if (p.password_changed) parts.push("password updated");
      return parts.join(", ");
    }
    case "AccountDelete":
      return `userid=${esc(p.userid)}`;
    case "BookCreate":
      return `book ${bookRef(p.book_id)}, isbn=${esc(p.book.isbn)}`;
    case "BookModify": {
      const diffs = [];
      for (const k of ["isbn", "name", "author", "keyword", "price"]) {
        if (p.before[k] !== p.after[k]) {
          diffs.push(`${k}: "${esc(p.before[k])}" -> "${esc(p.after[k])}"`);
        }
      }
      return `book ${bookRef(p.book_id)} | ${diffs.join("; ") || "no visible diff"}`;
    }
    case "BookStock": {
      const sign = p.delta_stock > 0 ? "+" : "";
      return `book ${bookRef(p.book_id)}, delta_stock=${sign}${p.delta_stock}, amount=${esc(p.amount)}`;
    }
    default:
      return esc(JSON.stringify(p));
  }
}

function renderFilteredLogRows(events, booksById) {
  const filtered = [...events]
    .reverse()
    .filter((ev) => state.logFilterType === "all" || ev.type === state.logFilterType)
    .filter(
      (ev) =>
        !state.logFilterOp ||
        (ev.operator_id || "").toLowerCase().includes(state.logFilterOp.toLowerCase())
    );

  const rows =
    filtered.length === 0
      ? `<tr><td colspan="4" class="empty-state">无匹配的日志事件</td></tr>`
      : filtered
          .map(
            (ev) => `
              <tr>
                <td class="mono">#${ev.id}</td>
                <td class="mono">${esc(ev.operator_id || "-")}</td>
                <td><span class="tag">${esc(ev.type)}</span></td>
                <td class="mono" style="font-size:12px;">${formatEventDetail(ev, booksById)}</td>
              </tr>
            `
          )
          .join("");

  return { rows, count: filtered.length };
}

function renderReportsView() {
  const { finance, logs } = state;
  const events = logs.events;
  const booksById = logs.books_by_id;
  const netCents = (finance.income_cents || 0) - (finance.expense_cents || 0);

  let bodyHtml = "";
  if (state.reportTab === "finance") {
    const stockEvents = events.filter((e) => e.type === "BookStock");
    const rows =
      stockEvents.length === 0
        ? `<tr><td colspan="5" class="empty-state">暂无 BookStock 财务记录</td></tr>`
        : [...stockEvents]
            .reverse()
            .map((ev) => {
              const p = ev.payload;
              const isIncome = p.delta_stock < 0;
              const b = booksById[String(p.book_id)];
              return `
                <tr>
                  <td class="mono">#${ev.id}</td>
                  <td class="mono">${esc(ev.operator_id || "-")}</td>
                  <td class="mono">#${p.book_id}${b ? ` (${esc(b.isbn)})` : ""}</td>
                  <td class="right mono">${p.delta_stock > 0 ? `+${p.delta_stock}` : p.delta_stock}</td>
                  <td class="right mono ${isIncome ? "pos" : "neg"}">${isIncome ? "+" : "-"} ${esc(p.amount)}</td>
                </tr>
              `;
            })
            .join("");

    bodyHtml = `
      <div class="chart-card">
        <div class="row-between" style="margin-bottom:8px;">
          <span style="font-size:13px;font-weight:500;">累计收支趋势（按 Event #id）</span>
          <div class="row" style="font-size:12px;">
            <span class="pos">● 收入 (delta_stock &lt; 0)</span>
            <span class="neg">● 支出 (delta_stock &gt; 0)</span>
          </div>
        </div>
        ${buildFinanceChartSvg(stockEvents)}
      </div>
      <div class="table-wrap">
        <table>
          <thead>
            <tr>
              <th>Event</th>
              <th>operator_id</th>
              <th>book_id (ISBN)</th>
              <th class="right">delta_stock</th>
              <th class="right">amount</th>
            </tr>
          </thead>
          <tbody>${rows}</tbody>
        </table>
      </div>
    `;
  } else if (state.reportTab === "employee") {
    const stats = new Map();
    for (const ev of events) {
      const op = ev.operator_id || "(system)";
      if (!stats.has(op)) {
        stats.set(op, {
          operator: op,
          total: 0,
          BookCreate: 0,
          BookModify: 0,
          BookStock: 0,
          Account: 0,
        });
      }
      const s = stats.get(op);
      s.total += 1;
      if (ev.type === "BookCreate") s.BookCreate += 1;
      else if (ev.type === "BookModify") s.BookModify += 1;
      else if (ev.type === "BookStock") s.BookStock += 1;
      else s.Account += 1;
    }
    const list = [...stats.values()].sort((a, b) => b.total - a.total);
    const rows =
      list.length === 0
        ? `<tr><td colspan="6" class="empty-state">暂无操作记录</td></tr>`
        : list
            .map(
              (s) => `
                <tr>
                  <td class="mono">${esc(s.operator)}</td>
                  <td class="right mono">${s.total}</td>
                  <td class="right mono">${s.BookCreate}</td>
                  <td class="right mono">${s.BookModify}</td>
                  <td class="right mono">${s.BookStock}</td>
                  <td class="right mono">${s.Account}</td>
                </tr>
              `
            )
            .join("");

    bodyHtml = `
      <div class="table-wrap">
        <table>
          <thead>
            <tr>
              <th>operator_id</th>
              <th class="right">总事件数</th>
              <th class="right">BookCreate</th>
              <th class="right">BookModify</th>
              <th class="right">BookStock</th>
              <th class="right">Account*</th>
            </tr>
          </thead>
          <tbody>${rows}</tbody>
        </table>
      </div>
    `;
  } else {
    const { rows, count } = renderFilteredLogRows(events, booksById);

    bodyHtml = `
      <div class="toolbar" style="margin-bottom:12px;">
        <div class="row" style="flex-wrap:wrap;">
          <select id="log-type-filter" style="width:160px;">
            <option value="all"${state.logFilterType === "all" ? " selected" : ""}>全部事件类型</option>
            <option value="AccountCreate"${state.logFilterType === "AccountCreate" ? " selected" : ""}>AccountCreate</option>
            <option value="AccountModify"${state.logFilterType === "AccountModify" ? " selected" : ""}>AccountModify</option>
            <option value="AccountDelete"${state.logFilterType === "AccountDelete" ? " selected" : ""}>AccountDelete</option>
            <option value="BookCreate"${state.logFilterType === "BookCreate" ? " selected" : ""}>BookCreate</option>
            <option value="BookModify"${state.logFilterType === "BookModify" ? " selected" : ""}>BookModify</option>
            <option value="BookStock"${state.logFilterType === "BookStock" ? " selected" : ""}>BookStock</option>
          </select>
          <input
            type="text"
            id="log-op-filter"
            value="${esc(state.logFilterOp)}"
            placeholder="按 operator_id 筛选"
            style="width:180px;"
          />
        </div>
        <span class="muted" id="log-count" style="font-size:12px;">共 ${count} / ${events.length} 条事件</span>
      </div>
      <div class="table-wrap">
        <table>
          <thead>
            <tr>
              <th>#id</th>
              <th>operator_id</th>
              <th>type</th>
              <th>payload</th>
            </tr>
          </thead>
          <tbody id="log-tbody">${rows}</tbody>
        </table>
      </div>
    `;
  }

  $("app").innerHTML = `
    <div class="metrics-grid">
      <div class="metric-card">
        <div class="metric-label">收入 (show finance)</div>
        <div class="metric-value pos">${finance.empty ? "-" : `+ ${esc(finance.income)}`}</div>
      </div>
      <div class="metric-card">
        <div class="metric-label">支出 (show finance)</div>
        <div class="metric-value neg">${finance.empty ? "-" : `- ${esc(finance.expense)}`}</div>
      </div>
      <div class="metric-card">
        <div class="metric-label">净额</div>
        <div class="metric-value">${finance.empty ? "-" : formatCents(netCents)}</div>
      </div>
    </div>

    <div class="toolbar">
      <div class="segmented">
        <button type="button" class="${state.reportTab === "finance" ? "active" : ""}" data-rtab="finance">report finance</button>
        <button type="button" class="${state.reportTab === "employee" ? "active" : ""}" data-rtab="employee">report employee</button>
        <button type="button" class="${state.reportTab === "log" ? "active" : ""}" data-rtab="log">log</button>
      </div>
      <form class="row" id="finance-count-form">
        <input
          type="text"
          name="count"
          value="${esc(state.finance.count)}"
          placeholder="最近 Count 笔（空=全部）"
          style="width:190px;"
        />
        <button class="btn" type="submit">查询</button>
      </form>
    </div>

    ${bodyHtml}
  `;

  document.querySelectorAll("[data-rtab]").forEach((btn) => {
    btn.addEventListener("click", () => {
      state.reportTab = btn.dataset.rtab;
      render();
    });
  });

  $("finance-count-form").addEventListener("submit", async (e) => {
    e.preventDefault();
    const raw = new FormData(e.target).get("count").trim();
    const prev = state.finance.count;
    state.finance.count = raw;
    try {
      await refreshReportsData();
      render();
    } catch (err) {
      state.finance.count = prev;
      toast(err.message, true);
    }
  });

  if (state.reportTab === "log") {
    const updateLogTable = () => {
      const { rows, count } = renderFilteredLogRows(events, booksById);
      $("log-tbody").innerHTML = rows;
      $("log-count").textContent = `共 ${count} / ${events.length} 条事件`;
    };
    $("log-type-filter").addEventListener("change", (e) => {
      state.logFilterType = e.target.value;
      updateLogTable();
    });
    $("log-op-filter").addEventListener("input", (e) => {
      state.logFilterOp = e.target.value;
      updateLogTable();
    });
  }
}

/* ---------- Book Management Drawer ---------- */

function openBookDrawer() {
  const { selected_book_id, selected_book } = state.session.current;
  if (selected_book_id === null || !selected_book) return;

  const isMod = state.drawerTab === "modify";
  const drawer = $("book-drawer");
  drawer.innerHTML = `
    <div class="row-between">
      <div>
        <div class="card-title">管理选中图书</div>
        <div class="muted mono" style="font-size:12px;">#${selected_book_id} · ${esc(selected_book.isbn)} · 库存 ${selected_book.stock}</div>
      </div>
      <button class="btn btn-sm" id="drawer-close" type="button">关闭</button>
    </div>

    <div class="segmented" style="align-self:flex-start;">
      <button type="button" class="${isMod ? "active" : ""}" data-dtab="modify">编辑信息 (modify)</button>
      <button type="button" class="${!isMod ? "active" : ""}" data-dtab="import">图书进货 (import)</button>
    </div>

    ${
      isMod
        ? `<form class="form-stack" id="modify-book-form">
            <div class="field">
              <label>ISBN (仅在需要更改时修改)</label>
              <input type="text" name="isbn" value="${esc(selected_book.isbn)}" />
            </div>
            <div class="field">
              <label>书名 (name)</label>
              <input type="text" name="name" value="${esc(selected_book.name)}" />
            </div>
            <div class="field">
              <label>作者 (author)</label>
              <input type="text" name="author" value="${esc(selected_book.author)}" />
            </div>
            <div class="field">
              <label>关键词 (keyword，用 | 分隔且不可重复)</label>
              <input type="text" name="keyword" value="${esc(selected_book.keyword)}" />
            </div>
            <div class="field">
              <label>单价 (price，最多两位小数)</label>
              <input type="text" name="price" value="${esc(selected_book.price)}" />
            </div>
            <button class="btn btn-primary" type="submit">保存变更</button>
          </form>`
        : `<form class="form-stack" id="import-book-form">
            <div class="field">
              <label>进货数量 (Quantity，正整数)</label>
              <input type="number" name="quantity" min="1" step="1" required />
            </div>
            <div class="field">
              <label>交易总额 (TotalCost，正数，最多两位小数)</label>
              <input type="text" name="total_cost" placeholder="例如 120.00" required />
            </div>
            <button class="btn btn-primary" type="submit">确认进货</button>
          </form>`
    }
  `;

  $("drawer-overlay").classList.remove("hidden");
  drawer.classList.remove("hidden");
  drawer.setAttribute("aria-hidden", "false");

  $("drawer-close").addEventListener("click", closeDrawer);
  drawer.querySelectorAll("[data-dtab]").forEach((btn) => {
    btn.addEventListener("click", () => {
      state.drawerTab = btn.dataset.dtab;
      openBookDrawer();
    });
  });

  if (isMod) {
    $("modify-book-form").addEventListener("submit", async (e) => {
      e.preventDefault();
      const fd = new FormData(e.target);
      const patch = {};
      const nextIsbn = fd.get("isbn");
      const nextName = fd.get("name");
      const nextAuthor = fd.get("author");
      const nextKeyword = fd.get("keyword");
      const nextPrice = fd.get("price");

      if (nextIsbn !== selected_book.isbn) patch.isbn = nextIsbn;
      if (nextName !== selected_book.name) patch.name = nextName;
      if (nextAuthor !== selected_book.author) patch.author = nextAuthor;
      if (nextKeyword !== selected_book.keyword) patch.keyword = nextKeyword;
      if (nextPrice !== selected_book.price) patch.price = nextPrice;

      if (Object.keys(patch).length === 0) {
        toast("未修改任何字段", true);
        return;
      }

      try {
        await api("/api/books/selected", { method: "PATCH", body: patch });
        toast("图书信息已更新");
        await syncAndRender();
        openBookDrawer();
      } catch (err) {
        toast(err.message, true);
      }
    });
  } else {
    $("import-book-form").addEventListener("submit", async (e) => {
      e.preventDefault();
      const fd = new FormData(e.target);
      try {
        await api("/api/books/import", {
          method: "POST",
          body: {
            quantity: fd.get("quantity").trim(),
            total_cost: fd.get("total_cost").trim(),
          },
        });
        toast("进货成功");
        await syncAndRender();
        openBookDrawer();
      } catch (err) {
        toast(err.message, true);
      }
    });
  }
}

function closeDrawer() {
  $("drawer-overlay").classList.add("hidden");
  $("book-drawer").classList.add("hidden");
  $("book-drawer").setAttribute("aria-hidden", "true");
}

/* ---------- Modals ---------- */

function openModal(html) {
  $("modal").innerHTML = html;
  $("modal-overlay").classList.remove("hidden");
  $("modal").classList.remove("hidden");
}

function closeModal() {
  $("modal-overlay").classList.add("hidden");
  $("modal").classList.add("hidden");
}

function openBuyModal(book) {
  openModal(`
    <h3 class="card-title">购买图书 (buy)</h3>
    <p class="card-desc mono">${esc(book.isbn)} · ${esc(book.name || "(未命名)")} · 单价 ${esc(book.price)} · 库存 ${book.stock}</p>
    <form class="form-stack" id="buy-form">
      <div class="field">
        <label>购买数量 (Quantity)</label>
        <input type="number" name="quantity" id="buy-qty" min="1" max="${Math.max(1, book.stock)}" value="1" required />
      </div>
      <div class="row-between" style="font-size:13px;">
        <span class="muted">预计总价</span>
        <span class="mono" style="font-weight:600;" id="buy-preview">${esc(book.price)}</span>
      </div>
      <div class="row" style="justify-content:flex-end;">
        <button class="btn" type="button" id="modal-cancel">取消</button>
        <button class="btn btn-primary" type="submit">确认购买</button>
      </div>
    </form>
  `);

  $("modal-cancel").addEventListener("click", closeModal);
  $("buy-qty").addEventListener("input", (e) => {
    const q = Math.max(0, parseInt(e.target.value || "0", 10));
    $("buy-preview").textContent = formatCents(q * book.price_cents);
  });

  $("buy-form").addEventListener("submit", async (e) => {
    e.preventDefault();
    const qty = new FormData(e.target).get("quantity").trim();
    try {
      const res = await api("/api/books/buy", {
        method: "POST",
        body: { isbn: book.isbn, quantity: qty },
      });
      closeModal();
      toast(`购买成功，总金额 ${res.total}`);
      await syncAndRender();
    } catch (err) {
      toast(err.message, true);
    }
  });
}

function openSelectIsbnModal() {
  openModal(`
    <h3 class="card-title">选择或创建图书 (select)</h3>
    <p class="card-desc">若 ISBN 不存在，将创建仅包含该 ISBN 的新图书并选中。</p>
    <form class="form-stack" id="select-form">
      <div class="field">
        <label>ISBN (ASCII 可见字符，最多 20 位)</label>
        <input type="text" name="isbn" required />
      </div>
      <div class="row" style="justify-content:flex-end;">
        <button class="btn" type="button" id="modal-cancel">取消</button>
        <button class="btn btn-primary" type="submit">选中并管理</button>
      </div>
    </form>
  `);

  $("modal-cancel").addEventListener("click", closeModal);
  $("select-form").addEventListener("submit", async (e) => {
    e.preventDefault();
    const isbn = new FormData(e.target).get("isbn").trim();
    try {
      await api("/api/books/select", { method: "POST", body: { isbn } });
      closeModal();
      await syncAndRender();
      state.drawerTab = "modify";
      openBookDrawer();
    } catch (err) {
      toast(err.message, true);
    }
  });
}

function openPasswdModal(defaultUser) {
  const isOwner = state.session.current.privilege >= 7;
  openModal(`
    <h3 class="card-title">修改密码 (passwd)</h3>
    <p class="card-desc">${isOwner ? "{7} 权限可省略 CurrentPassword。" : "需提供原密码。"}</p>
    <form class="form-stack" id="modal-passwd-form">
      <div class="field">
        <label>UserID</label>
        <input type="text" name="userid" value="${esc(defaultUser)}" required />
      </div>
      <div class="field">
        <label>CurrentPassword${isOwner ? " (可选)" : ""}</label>
        <input type="password" name="current_password" ${isOwner ? "" : "required"} />
      </div>
      <div class="field">
        <label>NewPassword</label>
        <input type="password" name="new_password" required />
      </div>
      <div class="row" style="justify-content:flex-end;">
        <button class="btn" type="button" id="modal-cancel">取消</button>
        <button class="btn btn-primary" type="submit">保存</button>
      </div>
    </form>
  `);

  $("modal-cancel").addEventListener("click", closeModal);
  $("modal-passwd-form").addEventListener("submit", async (e) => {
    e.preventDefault();
    const fd = new FormData(e.target);
    try {
      await api("/api/accounts/passwd", {
        method: "PUT",
        body: {
          userid: fd.get("userid").trim(),
          current_password: fd.get("current_password"),
          new_password: fd.get("new_password"),
        },
      });
      closeModal();
      toast("密码已修改");
    } catch (err) {
      toast(err.message, true);
    }
  });
}

/* ---------- Root Render & Global Listeners ---------- */

function render() {
  renderTopbar();
  if (state.session.current.privilege === 0) {
    renderAuthView();
  } else if (state.tab === "books") {
    renderBooksView();
  } else if (state.tab === "accounts") {
    renderAccountsView();
  } else if (state.tab === "reports") {
    renderReportsView();
  }
}

$("user-btn").addEventListener("click", (e) => {
  e.stopPropagation();
  state.popoverOpen = !state.popoverOpen;
  renderPopover();
});

$("selected-pill").addEventListener("click", () => {
  state.drawerTab = "modify";
  openBookDrawer();
});

$("drawer-overlay").addEventListener("click", closeDrawer);
$("modal-overlay").addEventListener("click", closeModal);

document.addEventListener("click", (e) => {
  if (state.popoverOpen && !$("session-popover").contains(e.target) && e.target !== $("user-btn")) {
    state.popoverOpen = false;
    renderPopover();
  }
});

syncAndRender();
