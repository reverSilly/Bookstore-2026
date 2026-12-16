import { api } from './api.js';

const state = {
  session: {
    current_user: '',
    current_privilege: 0,
    selected_id: null,
    selected_book: null,
    stack: [],
  },
  view: 'books',
  books: [],
  logs: [],
  buyTarget: null,
};

const $ = (id) => document.getElementById(id);

function escapeHtml(str) {
  return String(str ?? '')
    .replaceAll('&', '&amp;')
    .replaceAll('<', '&lt;')
    .replaceAll('>', '&gt;')
    .replaceAll('"', '&quot;')
    .replaceAll("'", '&#39;');
}

function formatCents(cents) {
  const neg = cents < 0;
  const abs = Math.abs(cents);
  const whole = Math.floor(abs / 100);
  const frac = String(abs % 100).padStart(2, '0');
  return `${neg ? '-' : ''}${whole}.${frac}`;
}

function toast(message, isError = false) {
  const el = document.createElement('div');
  el.className = `toast${isError ? ' error' : ''}`;
  el.textContent = message;
  $('toast-container').appendChild(el);
  setTimeout(() => el.remove(), 3200);
}

// ---------- Session & Navigation ----------

function updateSessionUI(session) {
  state.session = session;
  const priv = session.current_privilege;
  const loggedIn = priv > 0;

  $('session-user').textContent = loggedIn ? session.current_user : '未登录';
  $('session-priv').textContent = `{${priv}}`;
  $('stack-depth').textContent = `${session.stack.length} 层`;
  $('stack-actions').hidden = !loggedIn;
  $('self-passwd-section').hidden = !loggedIn;

  // Stack frames (top to bottom)
  const stackList = $('stack-list');
  if (session.stack.length === 0) {
    stackList.innerHTML = '<div class="muted" style="font-size:12px;">栈空（游客态）</div>';
  } else {
    stackList.innerHTML = [...session.stack]
      .reverse()
      .map((frame, idx) => {
        const isTop = idx === 0;
        const sel = frame.selected_book
          ? `sel: #${frame.selected_id} (${escapeHtml(frame.selected_book.isbn)})`
          : 'sel: -';
        return `
          <div class="stack-item${isTop ? ' top' : ''}">
            <span>${escapeHtml(frame.user)} <span class="mono muted">{${frame.privilege}}</span></span>
            <span class="stack-sel">${sel}</span>
          </div>
        `;
      })
      .join('');
  }

  // Selected book pill
  const pill = $('selected-pill');
  if (priv >= 3 && session.selected_book) {
    pill.hidden = false;
    $('selected-pill-text').textContent = `#${session.selected_id} ${session.selected_book.isbn}`;
  } else {
    pill.hidden = true;
  }

  // Nav visibility
  $('main-nav').hidden = !loggedIn;
  document.querySelectorAll('#main-nav .nav-btn').forEach((btn) => {
    const minPriv = Number(btn.dataset.minPriv || 1);
    btn.hidden = priv < minPriv;
  });

  // Privilege-specific controls
  $('btn-select-isbn').hidden = priv < 3;
  $('delete-account-card').hidden = priv < 7;

  // useradd privilege options: strictly lower than current privilege
  const privSelect = $('useradd-priv');
  privSelect.innerHTML = '';
  if (priv > 1) privSelect.add(new Option('{1} 顾客', '1'));
  if (priv > 3) privSelect.add(new Option('{3} 员工', '3'));

  // Route guard
  if (!loggedIn) {
    showView('guest');
  } else {
    if (state.view === 'guest') state.view = 'books';
    if (state.view === 'accounts' && priv < 3) state.view = 'books';
    if (state.view === 'reports' && priv < 7) state.view = 'books';
    showView(state.view);
  }
}

function showView(name) {
  state.view = name;
  $('view-guest').hidden = name !== 'guest';
  $('view-books').hidden = name !== 'books';
  $('view-accounts').hidden = name !== 'accounts';
  $('view-reports').hidden = name !== 'reports';

  document.querySelectorAll('#main-nav .nav-btn').forEach((btn) => {
    btn.classList.toggle('active', btn.dataset.view === name);
  });

  if (name === 'books') loadBooks();
  if (name === 'reports') loadReports();
}

// ---------- Books ----------

async function loadBooks() {
  const field = $('search-field').value;
  const value = $('search-value').value;
  try {
    const data = await api.getBooks(field, value);
    state.books = data.books;
    renderBooks();
  } catch (err) {
    toast(err.message, true);
  }
}

function renderBooks() {
  const tbody = $('books-tbody');
  const priv = state.session.current_privilege;
  if (state.books.length === 0) {
    tbody.innerHTML = '';
    $('books-empty').hidden = false;
    return;
  }
  $('books-empty').hidden = true;
  tbody.innerHTML = state.books
    .map((b, idx) => {
      const kws = b.keyword
        ? b.keyword
            .split('|')
            .filter(Boolean)
            .map((k) => `<span class="kw-tag">${escapeHtml(k)}</span>`)
            .join('')
        : '<span class="muted">-</span>';
      const manageBtn =
        priv >= 3
          ? `<button type="button" class="btn btn-sm" data-manage-idx="${idx}">管理</button>`
          : '';
      return `
        <tr>
          <td class="mono">${escapeHtml(b.isbn)}</td>
          <td>${escapeHtml(b.name) || '<span class="muted">-</span>'}</td>
          <td>${escapeHtml(b.author) || '<span class="muted">-</span>'}</td>
          <td><div class="kw-list">${kws}</div></td>
          <td class="num">${escapeHtml(b.price.formatted)}</td>
          <td class="num">${b.stock}</td>
          <td class="actions-col">
            <div class="row-actions">
              <button type="button" class="btn btn-sm" data-buy-idx="${idx}">购买</button>
              ${manageBtn}
            </div>
          </td>
        </tr>
      `;
    })
    .join('');
}

function openBuyModal(book) {
  state.buyTarget = book;
  const form = $('buy-form');
  form.isbn.value = book.isbn;
  form.quantity.value = '1';
  $('buy-book-meta').innerHTML = `
    <div class="strong">${escapeHtml(book.name || '(未命名)')}</div>
    <div class="mono muted">ISBN: ${escapeHtml(book.isbn)} · 单价: ${escapeHtml(book.price.formatted)} · 库存: ${book.stock}</div>
  `;
  updateBuyPreview();
  $('buy-modal').hidden = false;
}

function updateBuyPreview() {
  if (!state.buyTarget) return;
  const qty = Math.max(0, parseInt($('buy-qty').value || '0', 10));
  $('buy-total-preview').textContent = formatCents(state.buyTarget.price.cents * qty);
}

function openDrawer() {
  const book = state.session.selected_book;
  if (!book) {
    toast('当前未选中图书', true);
    return;
  }
  $('drawer-subtitle').textContent = `#${state.session.selected_id} · ${book.isbn} · 库存 ${book.stock}`;
  const form = $('modify-form');
  form.isbn.value = book.isbn;
  form.name.value = book.name;
  form.author.value = book.author;
  form.keyword.value = book.keyword;
  form.price.value = book.price.formatted;

  $('import-form').reset();
  $('drawer-backdrop').hidden = false;
  $('book-drawer').hidden = false;
}

function closeDrawer() {
  $('drawer-backdrop').hidden = true;
  $('book-drawer').hidden = true;
}

// ---------- Reports & Logs ----------

async function loadReports() {
  await Promise.all([loadFinanceSummary(), loadLogs()]);
}

async function loadFinanceSummary() {
  const count = $('finance-count').value.trim();
  try {
    const data = await api.getFinance(count);
    if (data.empty || !data.summary) {
      $('metric-income').textContent = '0.00';
      $('metric-expense').textContent = '0.00';
      $('metric-net').textContent = '0.00';
      $('metric-net').className = 'metric-value';
      return;
    }
    const { income, expense } = data.summary;
    const net = income.cents - expense.cents;
    $('metric-income').textContent = income.formatted;
    $('metric-expense').textContent = expense.formatted;
    $('metric-net').textContent = formatCents(net);
    $('metric-net').className = `metric-value ${net > 0 ? 'pos' : net < 0 ? 'neg' : ''}`;
  } catch (err) {
    toast(err.message, true);
  }
}

async function loadLogs() {
  try {
    const data = await api.getLogs();
    state.logs = data.events;
    renderFinanceReport();
    renderEmployeeReport();
    renderRawLogs();
  } catch (err) {
    toast(err.message, true);
  }
}

function renderFinanceReport() {
  const stockEvents = state.logs.filter((ev) => ev.type === 'BookStock');
  const tbody = $('finance-tbody');

  if (stockEvents.length === 0) {
    tbody.innerHTML = '';
    $('finance-empty').hidden = false;
    $('finance-chart').innerHTML = '<div class="empty-state">暂无 BookStock 交易事件</div>';
    return;
  }

  $('finance-empty').hidden = true;
  tbody.innerHTML = [...stockEvents]
    .reverse()
    .map((ev) => {
      const p = ev.payload;
      const isIncome = p.delta_stock < 0;
      const deltaText = p.delta_stock > 0 ? `+${p.delta_stock}` : `${p.delta_stock}`;
      const amountSign = isIncome ? '+' : '-';
      return `
        <tr>
          <td class="mono">#${ev.id}</td>
          <td class="mono">${escapeHtml(ev.operator_id)}</td>
          <td class="mono">#${p.book_id}</td>
          <td class="mono">${escapeHtml(p.current_isbn) || '-'}</td>
          <td class="num">${deltaText}</td>
          <td class="num ${isIncome ? 'pos' : 'neg'}">${amountSign} ${escapeHtml(p.amount.formatted)}</td>
        </tr>
      `;
    })
    .join('');

  renderFinanceSVG(stockEvents);
}

function renderFinanceSVG(stockEvents) {
  let cumIn = 0;
  let cumOut = 0;
  const points = stockEvents.map((ev) => {
    if (ev.payload.delta_stock < 0) cumIn += ev.payload.amount.cents;
    else cumOut += ev.payload.amount.cents;
    return { id: ev.id, inc: cumIn, exp: cumOut };
  });

  const W = 880;
  const H = 180;
  const padL = 58;
  const padR = 18;
  const padT = 14;
  const padB = 26;
  const plotW = W - padL - padR;
  const plotH = H - padT - padB;

  const maxVal = Math.max(100, ...points.map((p) => Math.max(p.inc, p.exp)));
  const xAt = (i) =>
    points.length === 1 ? padL + plotW / 2 : padL + (i / (points.length - 1)) * plotW;
  const yAt = (v) => padT + plotH - (v / maxVal) * plotH;

  const toPolyline = (key) =>
    points.map((p, i) => `${xAt(i).toFixed(1)},${yAt(p[key]).toFixed(1)}`).join(' ');

  const gridLines = [0, 0.5, 1]
    .map((ratio) => {
      const val = Math.round(maxVal * ratio);
      const y = yAt(val).toFixed(1);
      return `
        <line x1="${padL}" y1="${y}" x2="${W - padR}" y2="${y}" stroke="#e5e7eb" stroke-dasharray="3,3" />
        <text x="${padL - 8}" y="${Number(y) + 4}" text-anchor="end" fill="#6b7280" font-size="11" font-family="monospace">${formatCents(val)}</text>
      `;
    })
    .join('');

  const firstId = points[0].id;
  const lastId = points[points.length - 1].id;

  $('finance-chart').innerHTML = `
    <svg viewBox="0 0 ${W} ${H}" width="100%" height="180" role="img" aria-label="收支累计趋势">
      ${gridLines}
      <polyline fill="none" stroke="#15803d" stroke-width="2" points="${toPolyline('inc')}" />
      <polyline fill="none" stroke="#b91c1c" stroke-width="2" points="${toPolyline('exp')}" />
      ${points
        .map(
          (p, i) => `
          <circle cx="${xAt(i).toFixed(1)}" cy="${yAt(p.inc).toFixed(1)}" r="3" fill="#15803d" />
          <circle cx="${xAt(i).toFixed(1)}" cy="${yAt(p.exp).toFixed(1)}" r="3" fill="#b91c1c" />
        `
        )
        .join('')}
      <text x="${padL}" y="${H - 6}" fill="#6b7280" font-size="11" font-family="monospace">#${firstId}</text>
      <text x="${W - padR}" y="${H - 6}" text-anchor="end" fill="#6b7280" font-size="11" font-family="monospace">#${lastId}</text>
    </svg>
  `;
}

function renderEmployeeReport() {
  const byOp = new Map();
  for (const ev of state.logs) {
    const op = ev.operator_id || '(system)';
    if (!byOp.has(op)) {
      byOp.set(op, { op, total: 0, account: 0, book: 0, stockIn: 0, stockOut: 0 });
    }
    const row = byOp.get(op);
    row.total += 1;
    if (ev.type.startsWith('Account')) row.account += 1;
    else if (ev.type === 'BookCreate' || ev.type === 'BookModify') row.book += 1;
    else if (ev.type === 'BookStock') {
      if (ev.payload.delta_stock > 0) row.stockIn += 1;
      else row.stockOut += 1;
    }
  }

  const rows = [...byOp.values()].sort((a, b) => b.total - a.total);
  const tbody = $('employee-tbody');
  if (rows.length === 0) {
    tbody.innerHTML = '';
    $('employee-empty').hidden = false;
    return;
  }
  $('employee-empty').hidden = true;
  tbody.innerHTML = rows
    .map(
      (r) => `
      <tr>
        <td class="mono strong">${escapeHtml(r.op)}</td>
        <td class="num">${r.total}</td>
        <td class="num">${r.account}</td>
        <td class="num">${r.book}</td>
        <td class="num">${r.stockIn}</td>
        <td class="num">${r.stockOut}</td>
      </tr>
    `
    )
    .join('');
}

function formatEventPayload(ev) {
  const p = ev.payload;
  switch (ev.type) {
    case 'AccountCreate':
      return `userid=${p.account.userid}, username=${p.account.username}, privilege={${p.account.privilege}}`;
    case 'AccountModify':
      return `userid=${p.after.userid}${p.password_changed ? ', password updated' : ''}`;
    case 'AccountDelete':
      return `userid=${p.userid}`;
    case 'BookCreate':
      return `book_id=#${p.book_id}, isbn=${p.book.isbn}`;
    case 'BookModify': {
      const diffs = [];
      for (const k of ['isbn', 'name', 'author', 'keyword']) {
        if (p.before[k] !== p.after[k]) diffs.push(`${k}: "${p.before[k]}" -> "${p.after[k]}"`);
      }
      if (p.before.price.cents !== p.after.price.cents) {
        diffs.push(`price: ${p.before.price.formatted} -> ${p.after.price.formatted}`);
      }
      return `book_id=#${p.book_id}` + (diffs.length ? `, ${diffs.join('; ')}` : '');
    }
    case 'BookStock': {
      const delta = p.delta_stock > 0 ? `+${p.delta_stock}` : `${p.delta_stock}`;
      const isbnNote = p.current_isbn ? ` (${p.current_isbn})` : '';
      return `book_id=#${p.book_id}${isbnNote}, delta_stock=${delta}, amount=${p.amount.formatted}`;
    }
    default:
      return JSON.stringify(p);
  }
}

function renderRawLogs() {
  const typeFilter = $('log-type-filter').value;
  const opFilter = $('log-op-filter').value.trim().toLowerCase();

  const filtered = state.logs.filter((ev) => {
    if (typeFilter && ev.type !== typeFilter) return false;
    if (opFilter && !ev.operator_id.toLowerCase().includes(opFilter)) return false;
    return true;
  });

  const tbody = $('log-tbody');
  if (filtered.length === 0) {
    tbody.innerHTML = '';
    $('log-empty').hidden = false;
    return;
  }
  $('log-empty').hidden = true;
  tbody.innerHTML = [...filtered]
    .reverse()
    .map(
      (ev) => `
      <tr>
        <td class="mono">#${ev.id}</td>
        <td class="mono">${escapeHtml(ev.operator_id) || '<span class="muted">(init)</span>'}</td>
        <td><span class="event-badge">${escapeHtml(ev.type)}</span></td>
        <td class="payload-cell">${escapeHtml(formatEventPayload(ev))}</td>
      </tr>
    `
    )
    .join('');
}

// ---------- Event Listeners ----------

function bindEvents() {
  // Top nav
  document.querySelectorAll('#main-nav .nav-btn').forEach((btn) => {
    btn.addEventListener('click', () => showView(btn.dataset.view));
  });

  // Session popover toggle
  $('session-btn').addEventListener('click', (e) => {
    e.stopPropagation();
    $('session-popover').hidden = !$('session-popover').hidden;
  });
  document.addEventListener('click', (e) => {
    if (!$('session-popover').contains(e.target) && e.target !== $('session-btn')) {
      $('session-popover').hidden = true;
    }
  });

  // Popover actions
  $('su-form').addEventListener('submit', async (e) => {
    e.preventDefault();
    const fd = new FormData(e.target);
    try {
      const data = await api.su(fd.get('userid'), fd.get('password') || null);
      e.target.reset();
      $('session-popover').hidden = true;
      updateSessionUI(data.session);
      toast(`已切换到 ${data.session.current_user}`);
    } catch (err) {
      toast(err.message, true);
    }
  });

  $('btn-logout').addEventListener('click', async () => {
    try {
      const data = await api.logout();
      $('session-popover').hidden = true;
      closeDrawer();
      updateSessionUI(data.session);
      toast('已弹栈登出');
    } catch (err) {
      toast(err.message, true);
    }
  });

  $('btn-clear-stack').addEventListener('click', async () => {
    try {
      const data = await api.clearSession();
      $('session-popover').hidden = true;
      closeDrawer();
      updateSessionUI(data.session);
      toast('已清空登录栈');
    } catch (err) {
      toast(err.message, true);
    }
  });

  $('btn-open-passwd').addEventListener('click', () => {
    $('session-popover').hidden = true;
    const form = $('quick-passwd-form');
    form.reset();
    form.userid.value = state.session.current_user;
    $('passwd-modal').hidden = false;
  });

  // Guest tabs
  document.querySelectorAll('#guest-tabs .seg-btn').forEach((btn) => {
    btn.addEventListener('click', () => {
      document.querySelectorAll('#guest-tabs .seg-btn').forEach((b) => b.classList.remove('active'));
      btn.classList.add('active');
      const isLogin = btn.dataset.tab === 'login';
      $('guest-login-form').hidden = !isLogin;
      $('guest-register-form').hidden = isLogin;
    });
  });

  $('guest-login-form').addEventListener('submit', async (e) => {
    e.preventDefault();
    const fd = new FormData(e.target);
    try {
      const data = await api.su(fd.get('userid'), fd.get('password'));
      e.target.reset();
      updateSessionUI(data.session);
      toast(`欢迎，${data.session.current_user}`);
    } catch (err) {
      toast(err.message, true);
    }
  });

  $('guest-register-form').addEventListener('submit', async (e) => {
    e.preventDefault();
    const fd = new FormData(e.target);
    try {
      await api.register(fd.get('userid'), fd.get('password'), fd.get('username'));
      e.target.reset();
      toast('注册成功，请登录');
      document.querySelector('#guest-tabs .seg-btn[data-tab="login"]').click();
    } catch (err) {
      toast(err.message, true);
    }
  });

  // Book search
  $('search-field').addEventListener('change', (e) => {
    const isAll = e.target.value === 'all';
    $('search-value').disabled = isAll;
    if (isAll) {
      $('search-value').value = '';
      loadBooks();
    } else {
      $('search-value').focus();
    }
  });

  $('book-search-form').addEventListener('submit', (e) => {
    e.preventDefault();
    loadBooks();
  });

  // Book table actions
  $('books-tbody').addEventListener('click', async (e) => {
    const buyBtn = e.target.closest('[data-buy-idx]');
    if (buyBtn) {
      openBuyModal(state.books[Number(buyBtn.dataset.buyIdx)]);
      return;
    }
    const manageBtn = e.target.closest('[data-manage-idx]');
    if (manageBtn) {
      const book = state.books[Number(manageBtn.dataset.manageIdx)];
      try {
        const data = await api.selectBook(book.isbn);
        updateSessionUI(data.session);
        openDrawer();
      } catch (err) {
        toast(err.message, true);
      }
    }
  });

  // Selected pill & drawer
  $('selected-pill').addEventListener('click', openDrawer);
  $('drawer-close').addEventListener('click', closeDrawer);
  $('drawer-backdrop').addEventListener('click', closeDrawer);

  document.querySelectorAll('#drawer-tabs .seg-btn').forEach((btn) => {
    btn.addEventListener('click', () => {
      document.querySelectorAll('#drawer-tabs .seg-btn').forEach((b) => b.classList.remove('active'));
      btn.classList.add('active');
      const isMod = btn.dataset.tab === 'modify';
      $('modify-form').hidden = !isMod;
      $('import-form').hidden = isMod;
    });
  });

  $('modify-form').addEventListener('submit', async (e) => {
    e.preventDefault();
    const cur = state.session.selected_book;
    if (!cur) return;
    const fd = new FormData(e.target);
    const patch = {};
    for (const k of ['isbn', 'name', 'author', 'keyword']) {
      const val = fd.get(k);
      if (val !== cur[k]) patch[k] = val;
    }
    const priceVal = fd.get('price');
    if (priceVal !== cur.price.formatted) patch.price = priceVal;

    if (Object.keys(patch).length === 0) {
      toast('未检测到字段变更', true);
      return;
    }
    try {
      const data = await api.modifySelected(patch);
      updateSessionUI(data.session);
      openDrawer();
      loadBooks();
      toast('图书信息已更新');
    } catch (err) {
      toast(err.message, true);
    }
  });

  $('import-form').addEventListener('submit', async (e) => {
    e.preventDefault();
    const fd = new FormData(e.target);
    try {
      const data = await api.importSelected(fd.get('quantity'), fd.get('total_cost'));
      e.target.reset();
      updateSessionUI(data.session);
      openDrawer();
      loadBooks();
      toast('进货成功');
    } catch (err) {
      toast(err.message, true);
    }
  });

  // Select / Create ISBN modal
  $('btn-select-isbn').addEventListener('click', () => {
    $('select-form').reset();
    $('select-modal').hidden = false;
  });

  $('select-form').addEventListener('submit', async (e) => {
    e.preventDefault();
    const fd = new FormData(e.target);
    try {
      const data = await api.selectBook(fd.get('isbn'));
      $('select-modal').hidden = true;
      updateSessionUI(data.session);
      loadBooks();
      openDrawer();
      toast(`已选中 ${data.session.selected_book.isbn}`);
    } catch (err) {
      toast(err.message, true);
    }
  });

  // Buy modal
  $('buy-qty').addEventListener('input', updateBuyPreview);
  $('buy-form').addEventListener('submit', async (e) => {
    e.preventDefault();
    const fd = new FormData(e.target);
    try {
      const data = await api.buyBook(fd.get('isbn'), fd.get('quantity'));
      $('buy-modal').hidden = true;
      updateSessionUI(data.session);
      loadBooks();
      toast(`购买成功，总金额 ${data.total.formatted}`);
    } catch (err) {
      toast(err.message, true);
    }
  });

  // Modal close buttons
  document.querySelectorAll('[data-close-modal]').forEach((btn) => {
    btn.addEventListener('click', () => {
      $(btn.dataset.closeModal).hidden = true;
    });
  });

  // Accounts forms
  $('useradd-form').addEventListener('submit', async (e) => {
    e.preventDefault();
    const fd = new FormData(e.target);
    try {
      const data = await api.useradd(
        fd.get('userid'),
        fd.get('password'),
        fd.get('privilege'),
        fd.get('username')
      );
      e.target.reset();
      updateSessionUI(data.session);
      toast('账户已创建');
    } catch (err) {
      toast(err.message, true);
    }
  });

  const handlePasswdSubmit = async (e, modalId = null) => {
    e.preventDefault();
    const fd = new FormData(e.target);
    try {
      const data = await api.passwd(
        fd.get('userid'),
        fd.get('current_password') || null,
        fd.get('new_password')
      );
      e.target.reset();
      if (modalId) $(modalId).hidden = true;
      updateSessionUI(data.session);
      toast('密码已更新');
    } catch (err) {
      toast(err.message, true);
    }
  };

  $('passwd-form').addEventListener('submit', (e) => handlePasswdSubmit(e));
  $('quick-passwd-form').addEventListener('submit', (e) => handlePasswdSubmit(e, 'passwd-modal'));

  $('delete-user-form').addEventListener('submit', async (e) => {
    e.preventDefault();
    const fd = new FormData(e.target);
    const uid = fd.get('userid');
    try {
      const data = await api.deleteUser(uid);
      e.target.reset();
      updateSessionUI(data.session);
      toast(`已删除账户 ${uid}`);
    } catch (err) {
      toast(err.message, true);
    }
  });

  // Reports tabs & filters
  document.querySelectorAll('#report-tabs .seg-btn').forEach((btn) => {
    btn.addEventListener('click', () => {
      document.querySelectorAll('#report-tabs .seg-btn').forEach((b) => b.classList.remove('active'));
      btn.classList.add('active');
      const tab = btn.dataset.tab;
      $('tab-finance').hidden = tab !== 'finance';
      $('tab-employee').hidden = tab !== 'employee';
      $('tab-log').hidden = tab !== 'log';
    });
  });

  $('finance-count-form').addEventListener('submit', (e) => {
    e.preventDefault();
    loadFinanceSummary();
  });

  $('btn-refresh-logs').addEventListener('click', loadReports);
  $('log-type-filter').addEventListener('change', renderRawLogs);
  $('log-op-filter').addEventListener('input', renderRawLogs);
}

async function init() {
  bindEvents();
  try {
    const data = await api.getSession();
    updateSessionUI(data.session);
  } catch (err) {
    toast(`无法连接后端服务: ${err.message}`, true);
  }
}

init();
