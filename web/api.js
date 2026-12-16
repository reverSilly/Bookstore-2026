async function request(path, options = {}) {
  const init = {
    method: options.method || 'GET',
    headers: {},
  };
  if (options.body !== undefined) {
    init.headers['Content-Type'] = 'application/json';
    init.body = JSON.stringify(options.body);
  }
  const res = await fetch(path, init);
  let data;
  try {
    data = await res.json();
  } catch {
    throw new Error(`HTTP ${res.status}`);
  }
  if (!res.ok || !data.ok) {
    throw new Error(data.error || `HTTP ${res.status}`);
  }
  return data;
}

export const api = {
  getSession: () => request('/api/session'),
  su: (userid, password) => request('/api/session/su', { method: 'POST', body: { userid, password } }),
  logout: () => request('/api/session/logout', { method: 'POST' }),
  clearSession: () => request('/api/session/clear', { method: 'POST' }),

  register: (userid, password, username) =>
    request('/api/accounts/register', { method: 'POST', body: { userid, password, username } }),
  passwd: (userid, current_password, new_password) =>
    request('/api/accounts/passwd', { method: 'PUT', body: { userid, current_password, new_password } }),
  useradd: (userid, password, privilege, username) =>
    request('/api/accounts', { method: 'POST', body: { userid, password, privilege, username } }),
  deleteUser: (userid) =>
    request(`/api/accounts/${encodeURIComponent(userid)}`, { method: 'DELETE' }),

  getBooks: (field = 'all', value = '') => {
    const params = new URLSearchParams();
    params.set('field', field);
    if (field !== 'all') params.set('value', value);
    return request(`/api/books?${params.toString()}`);
  },
  buyBook: (isbn, quantity) =>
    request('/api/books/buy', { method: 'POST', body: { isbn, quantity } }),
  selectBook: (isbn) =>
    request('/api/books/select', { method: 'POST', body: { isbn } }),
  modifySelected: (patch) =>
    request('/api/books/selected', { method: 'PATCH', body: patch }),
  importSelected: (quantity, total_cost) =>
    request('/api/books/import', { method: 'POST', body: { quantity, total_cost } }),

  getFinance: (count) => {
    const q = count !== '' && count !== undefined && count !== null
      ? `?count=${encodeURIComponent(count)}`
      : '';
    return request(`/api/finance${q}`);
  },
  getLogs: () => request('/api/logs'),
};
