export function esc(str) {
  return String(str ?? "")
    .replaceAll("&", "&amp;")
    .replaceAll("<", "&lt;")
    .replaceAll(">", "&gt;")
    .replaceAll('"', "&quot;")
    .replaceAll("'", "&#39;");
}

export function formatCents(cents) {
  const n = Number(cents) || 0;
  const sign = n < 0 ? "-" : "";
  const abs = Math.abs(n);
  return `${sign}${Math.floor(abs / 100)}.${String(abs % 100).padStart(2, "0")}`;
}

export function privilegeLabel(priv) {
  if (priv === 7) return "{7}";
  if (priv === 3) return "{3}";
  if (priv === 1) return "{1}";
  return "{0}";
}

export function renderKeywords(keywordStr) {
  if (!keywordStr) return `<span class="muted">-</span>`;
  return `<div class="kw-list">${keywordStr
    .split("|")
    .filter(Boolean)
    .map((k) => `<span class="tag">${esc(k)}</span>`)
    .join("")}</div>`;
}

export function describeEvent(ev) {
  const p = ev.payload || {};
  switch (ev.type) {
    case "AccountCreate": {
      const a = p.account;
      return `userid=<span class="mono">${esc(a.userid)}</span>, username=${esc(a.username)}, privilege=<span class="mono">{${a.privilege}}</span>`;
    }
    case "AccountModify": {
      const diffs = [];
      if (p.before.username !== p.after.username) {
        diffs.push(`username: <span class="diff-old">${esc(p.before.username)}</span> &rarr; <span class="diff-new">${esc(p.after.username)}</span>`);
      }
      if (p.before.privilege !== p.after.privilege) {
        diffs.push(`privilege: <span class="diff-old">{${p.before.privilege}}</span> &rarr; <span class="diff-new">{${p.after.privilege}}</span>`);
      }
      if (p.password_changed) {
        diffs.push(`password updated`);
      }
      return `userid=<span class="mono">${esc(p.after.userid)}</span>${diffs.length ? " &middot; " + diffs.join(", ") : ""}`;
    }
    case "AccountDelete":
      return `userid=<span class="mono">${esc(p.userid)}</span>`;
    case "BookCreate":
      return `book_id=<span class="mono">#${p.book_id}</span>, isbn=<span class="mono">${esc(p.book.isbn)}</span>`;
    case "BookModify": {
      const fields = ["isbn", "name", "author", "keyword"];
      const diffs = [];
      for (const f of fields) {
        if (p.before[f] !== p.after[f]) {
          diffs.push(
            `<span class="diff-item">${f}: <span class="diff-old">${esc(p.before[f] || "(empty)")}</span> &rarr; <span class="diff-new">${esc(p.after[f] || "(empty)")}</span></span>`
          );
        }
      }
      if (p.before.price.cents !== p.after.price.cents) {
        diffs.push(
          `<span class="diff-item">price: <span class="diff-old mono">${esc(p.before.price.formatted)}</span> &rarr; <span class="diff-new mono">${esc(p.after.price.formatted)}</span></span>`
        );
      }
      return `book_id=<span class="mono">#${p.book_id}</span>${diffs.length ? " &middot; " + diffs.join("; ") : ""}`;
    }
    case "BookStock": {
      const delta = p.delta_stock > 0 ? `+${p.delta_stock}` : `${p.delta_stock}`;
      const flow = p.delta_stock < 0 ? `+ ${esc(p.amount.formatted)}` : `- ${esc(p.amount.formatted)}`;
      const flowClass = p.delta_stock < 0 ? "tag-income" : "tag-expense";
      const isbnHint = p.current_isbn ? ` (ISBN: <span class="mono">${esc(p.current_isbn)}</span>)` : "";
      return `book_id=<span class="mono">#${p.book_id}</span>${isbnHint}, delta_stock=<span class="mono">${delta}</span>, amount=<span class="tag ${flowClass} mono">${flow}</span>`;
    }
    default:
      return `<span class="mono">${esc(JSON.stringify(p))}</span>`;
  }
}

export function renderFinanceChart(stockEvents) {
  if (!stockEvents.length) {
    return `<div class="empty-state">暂无 BookStock 交易记录</div>`;
  }

  let cumIncome = 0;
  let cumExpense = 0;
  const points = stockEvents.map((ev) => {
    const p = ev.payload;
    if (p.delta_stock < 0) cumIncome += p.amount.cents;
    else if (p.delta_stock > 0) cumExpense += p.amount.cents;
    return { id: ev.id, income: cumIncome, expense: cumExpense };
  });

  const W = 720;
  const H = 180;
  const padL = 56;
  const padR = 16;
  const padT = 16;
  const padB = 26;
  const plotW = W - padL - padR;
  const plotH = H - padT - padB;
  const maxVal = Math.max(100, ...points.map((pt) => Math.max(pt.income, pt.expense)));

  const xAt = (i) =>
    points.length === 1 ? padL + plotW / 2 : padL + (i / (points.length - 1)) * plotW;
  const yAt = (v) => padT + plotH - (v / maxVal) * plotH;

  const incPath = points.map((pt, i) => `${i === 0 ? "M" : "L"}${xAt(i).toFixed(1)},${yAt(pt.income).toFixed(1)}`).join(" ");
  const expPath = points.map((pt, i) => `${i === 0 ? "M" : "L"}${xAt(i).toFixed(1)},${yAt(pt.expense).toFixed(1)}`).join(" ");

  const firstId = points[0].id;
  const lastId = points[points.length - 1].id;

  return `
    <div style="display:flex;justify-content:space-between;align-items:center;margin-bottom:8px;">
      <span class="muted" style="font-size:12px;">累计收支趋势（横轴为 Event #id）</span>
      <span style="font-size:12px;display:flex;gap:12px;">
        <span style="color:var(--income);">&#9679; 累计收入 (delta_stock &lt; 0)</span>
        <span style="color:var(--expense);">&#9679; 累计支出 (delta_stock &gt; 0)</span>
      </span>
    </div>
    <svg viewBox="0 0 ${W} ${H}" preserveAspectRatio="none">
      <line x1="${padL}" y1="${padT}" x2="${padL}" y2="${padT + plotH}" stroke="#e4e4e7" />
      <line x1="${padL}" y1="${padT + plotH}" x2="${W - padR}" y2="${padT + plotH}" stroke="#e4e4e7" />
      <line x1="${padL}" y1="${padT + plotH / 2}" x2="${W - padR}" y2="${padT + plotH / 2}" stroke="#f4f4f5" stroke-dasharray="4 4" />
      <text x="${padL - 8}" y="${padT + 4}" text-anchor="end" fill="#71717a" font-size="10" font-family="monospace">${formatCents(maxVal)}</text>
      <text x="${padL - 8}" y="${padT + plotH / 2 + 4}" text-anchor="end" fill="#71717a" font-size="10" font-family="monospace">${formatCents(Math.round(maxVal / 2))}</text>
      <text x="${padL - 8}" y="${padT + plotH + 4}" text-anchor="end" fill="#71717a" font-size="10" font-family="monospace">0.00</text>
      <text x="${padL}" y="${H - 6}" text-anchor="start" fill="#71717a" font-size="10" font-family="monospace">#${firstId}</text>
      <text x="${W - padR}" y="${H - 6}" text-anchor="end" fill="#71717a" font-size="10" font-family="monospace">#${lastId}</text>
      <path d="${incPath}" fill="none" stroke="#15803d" stroke-width="2" />
      <path d="${expPath}" fill="none" stroke="#b91c1c" stroke-width="2" />
      ${points
        .map(
          (pt, i) => `
          <circle cx="${xAt(i).toFixed(1)}" cy="${yAt(pt.income).toFixed(1)}" r="2.5" fill="#15803d"><title>Event #${pt.id} 累计收入 ${formatCents(pt.income)}</title></circle>
          <circle cx="${xAt(i).toFixed(1)}" cy="${yAt(pt.expense).toFixed(1)}" r="2.5" fill="#b91c1c"><title>Event #${pt.id} 累计支出 ${formatCents(pt.expense)}</title></circle>`
        )
        .join("")}
    </svg>
  `;
}
