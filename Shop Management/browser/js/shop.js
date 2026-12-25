const STORE = 'phoneway-shop-v1';
const JOB_FLOW = ['Received', 'Diagnosing', 'Waiting for parts', 'In repair', 'Ready', 'Delivered'];
const PAY_METHODS = ['Cash', 'UPI', 'Card', 'Bank transfer', 'Credit'];

export function emptyShop() {
  return {
    version: 1,
    settings: {
      shopName: 'Phoneway Shop',
      phone: '',
      address: '',
      taxId: '',
      taxRate: 0,
      currency: '₹',
      invoicePrefix: 'INV',
      jobPrefix: 'JOB'
    },
    customers: [],
    products: [],
    invoices: [],
    jobs: [],
    payments: [],
    movements: [],
    nextInvoice: 1,
    nextJob: 1
  };
}

export function parseMoney(text) {
  const value = String(text ?? '').trim();
  if (!/^\d+(\.\d{1,2})?$/.test(value)) throw Error('Enter an amount with up to 2 decimal places.');
  const [whole, fraction = ''] = value.split('.');
  const minor = Number(whole) * 100 + Number((fraction + '00').slice(0, 2));
  if (!Number.isSafeInteger(minor)) throw Error('Amount is too large.');
  return minor;
}

export function formatMoney(minor, symbol = '₹') {
  const sign = minor < 0 ? '-' : '';
  const value = Math.abs(minor);
  return sign + symbol + (value / 100).toLocaleString('en-IN', {minimumFractionDigits: 2, maximumFractionDigits: 2});
}

export function invoiceTotals(items, discountMinor, taxRate) {
  if (!items.length) throw Error('Add at least one item.');
  let subtotal = 0;
  for (const item of items) {
    if (!Number.isInteger(item.qty) || item.qty < 1) throw Error('Quantity must be a whole number of at least 1.');
    if (!Number.isInteger(item.price) || item.price < 0) throw Error('Item price is invalid.');
    subtotal += item.qty * item.price;
  }
  if (!Number.isInteger(discountMinor) || discountMinor < 0) throw Error('Discount is invalid.');
  if (discountMinor > subtotal) throw Error('Discount cannot exceed the subtotal.');
  if (!Number.isFinite(taxRate) || taxRate < 0 || taxRate > 100) throw Error('Tax rate must be between 0 and 100.');
  const taxable = subtotal - discountMinor;
  const tax = Math.round(taxable * taxRate / 100);
  return {subtotal, discount: discountMinor, tax, total: taxable + tax};
}

function uid() {
  if (globalThis.crypto?.randomUUID) return crypto.randomUUID();
  return 'id-' + Date.now().toString(36) + '-' + Math.random().toString(36).slice(2, 10);
}

function today() {
  const now = new Date();
  const month = String(now.getMonth() + 1).padStart(2, '0');
  const day = String(now.getDate()).padStart(2, '0');
  return now.getFullYear() + '-' + month + '-' + day;
}

function clean(text, max = 200) {
  return String(text ?? '').trim().slice(0, max);
}

function requireText(text, label, max = 200) {
  const value = clean(text, max);
  if (!value) throw Error(label + ' is required.');
  return value;
}

function find(list, id, label) {
  const item = list.find(entry => entry.id === id);
  if (!item) throw Error(label + ' was not found.');
  return item;
}

function nextNumber(shop, key, prefix) {
  const number = prefix + '-' + String(shop[key]).padStart(4, '0');
  shop[key] += 1;
  return number;
}

function moveStock(shop, product, delta, reason, ref) {
  const next = product.stock + delta;
  if (next < 0) throw Error(product.name + ' does not have enough stock.');
  product.stock = next;
  shop.movements.unshift({id: uid(), date: new Date().toISOString(), productId: product.id, name: product.name, delta, reason, ref});
  shop.movements = shop.movements.slice(0, 500);
}

export function addCustomer(shop, input) {
  const customer = {
    id: uid(),
    name: requireText(input.name, 'Customer name', 80),
    phone: clean(input.phone, 30),
    email: clean(input.email, 80),
    address: clean(input.address, 200),
    notes: clean(input.notes, 400),
    createdAt: new Date().toISOString()
  };
  shop.customers.unshift(customer);
  return customer;
}

export function updateCustomer(shop, id, input) {
  const customer = find(shop.customers, id, 'Customer');
  customer.name = requireText(input.name, 'Customer name', 80);
  customer.phone = clean(input.phone, 30);
  customer.email = clean(input.email, 80);
  customer.address = clean(input.address, 200);
  customer.notes = clean(input.notes, 400);
  return customer;
}

export function deleteCustomer(shop, id) {
  if (shop.invoices.some(invoice => invoice.customerId === id) || shop.jobs.some(job => job.customerId === id))
    throw Error('This customer has sales or repair jobs and cannot be deleted.');
  shop.customers = shop.customers.filter(customer => customer.id !== id);
}

export function addProduct(shop, input) {
  const sku = requireText(input.sku, 'SKU', 40).toUpperCase();
  if (shop.products.some(product => product.sku === sku)) throw Error('That SKU is already in inventory.');
  const stock = Number(input.stock);
  const reorder = Number(input.reorder);
  if (!Number.isInteger(stock) || stock < 0) throw Error('Opening stock must be a whole number.');
  if (!Number.isInteger(reorder) || reorder < 0) throw Error('Reorder level must be a whole number.');
  const product = {
    id: uid(),
    sku,
    name: requireText(input.name, 'Product name', 80),
    category: clean(input.category, 40) || 'General',
    cost: parseMoney(input.cost || '0'),
    price: parseMoney(input.price),
    stock: 0,
    reorder,
    unit: clean(input.unit, 16) || 'pcs'
  };
  shop.products.unshift(product);
  if (stock) moveStock(shop, product, stock, 'Opening stock', product.sku);
  return product;
}

export function updateProduct(shop, id, input) {
  const product = find(shop.products, id, 'Product');
  const sku = requireText(input.sku, 'SKU', 40).toUpperCase();
  if (shop.products.some(item => item.sku === sku && item.id !== id)) throw Error('That SKU is already in inventory.');
  const reorder = Number(input.reorder);
  if (!Number.isInteger(reorder) || reorder < 0) throw Error('Reorder level must be a whole number.');
  product.sku = sku;
  product.name = requireText(input.name, 'Product name', 80);
  product.category = clean(input.category, 40) || 'General';
  product.cost = parseMoney(input.cost || '0');
  product.price = parseMoney(input.price);
  product.reorder = reorder;
  product.unit = clean(input.unit, 16) || 'pcs';
  return product;
}

export function adjustStock(shop, id, delta, reason) {
  const product = find(shop.products, id, 'Product');
  const change = Number(delta);
  if (!Number.isInteger(change) || change === 0) throw Error('Stock change must be a non-zero whole number.');
  moveStock(shop, product, change, requireText(reason, 'Reason', 80), product.sku);
  return product;
}

export function recordSale(shop, input) {
  const items = (input.items || []).map(item => {
    const product = find(shop.products, item.productId, 'Product');
    const qty = Number(item.qty);
    if (!Number.isInteger(qty) || qty < 1) throw Error('Quantity must be a whole number of at least 1.');
    if (product.stock < qty) throw Error(product.name + ' has only ' + product.stock + ' in stock.');
    return {productId: product.id, sku: product.sku, name: product.name, qty, price: product.price, cost: product.cost};
  });
  const discount = input.discount ? parseMoney(input.discount) : 0;
  const totals = invoiceTotals(items, discount, Number(shop.settings.taxRate) || 0);
  const paid = input.paid ? parseMoney(input.paid) : 0;
  if (paid > totals.total) throw Error('Payment cannot exceed the invoice total.');
  const customer = input.customerId ? find(shop.customers, input.customerId, 'Customer') : null;
  const invoice = {
    id: uid(),
    number: nextNumber(shop, 'nextInvoice', shop.settings.invoicePrefix || 'INV'),
    date: input.date || today(),
    customerId: customer?.id || '',
    customerName: customer?.name || 'Walk-in customer',
    customerPhone: customer?.phone || '',
    items,
    ...totals,
    paid,
    method: PAY_METHODS.includes(input.method) ? input.method : 'Cash',
    note: clean(input.note, 200),
    status: paid >= totals.total ? 'Paid' : paid > 0 ? 'Partial' : 'Unpaid',
    voided: false
  };
  for (const item of items) moveStock(shop, find(shop.products, item.productId, 'Product'), -item.qty, 'Sale', invoice.number);
  shop.invoices.unshift(invoice);
  if (paid) {
    shop.payments.unshift({
      id: uid(), date: invoice.date, customerId: invoice.customerId, customerName: invoice.customerName,
      invoiceId: invoice.id, jobId: '', amount: paid, method: invoice.method, note: 'Sale ' + invoice.number
    });
  }
  return invoice;
}

export function voidSale(shop, id) {
  const invoice = find(shop.invoices, id, 'Invoice');
  if (invoice.voided) throw Error('This invoice is already void.');
  for (const item of invoice.items) {
    const product = shop.products.find(entry => entry.id === item.productId);
    if (product) moveStock(shop, product, item.qty, 'Void sale', invoice.number);
  }
  invoice.voided = true;
  invoice.status = 'Void';
  return invoice;
}

export function addPayment(shop, input) {
  const amount = parseMoney(input.amount);
  if (amount <= 0) throw Error('Payment must be greater than zero.');
  const method = PAY_METHODS.includes(input.method) ? input.method : 'Cash';
  if (input.invoiceId) {
    const invoice = find(shop.invoices, input.invoiceId, 'Invoice');
    if (invoice.voided) throw Error('A void invoice cannot take a payment.');
    const due = invoice.total - invoice.paid;
    if (amount > due) throw Error('Payment is more than the remaining balance.');
    invoice.paid += amount;
    invoice.status = invoice.paid >= invoice.total ? 'Paid' : 'Partial';
    const payment = {
      id: uid(), date: input.date || today(), customerId: invoice.customerId, customerName: invoice.customerName,
      invoiceId: invoice.id, jobId: '', amount, method, note: clean(input.note, 160) || ('Payment ' + invoice.number)
    };
    shop.payments.unshift(payment);
    return payment;
  }
  if (input.jobId) {
    const job = find(shop.jobs, input.jobId, 'Repair job');
    if (job.status === 'Cancelled') throw Error('A cancelled job cannot take a payment.');
    const due = job.total - job.paid;
    if (amount > due) throw Error('Payment is more than the remaining balance.');
    job.paid += amount;
    const payment = {
      id: uid(), date: input.date || today(), customerId: job.customerId, customerName: job.customerName,
      invoiceId: '', jobId: job.id, amount, method, note: clean(input.note, 160) || ('Payment ' + job.number)
    };
    shop.payments.unshift(payment);
    return payment;
  }
  throw Error('Choose an invoice or repair job for this payment.');
}

export function createJob(shop, input) {
  const customer = find(shop.customers, input.customerId, 'Customer');
  const estimate = input.estimate ? parseMoney(input.estimate) : 0;
  const job = {
    id: uid(),
    number: nextNumber(shop, 'nextJob', shop.settings.jobPrefix || 'JOB'),
    customerId: customer.id,
    customerName: customer.name,
    customerPhone: customer.phone,
    device: requireText(input.device, 'Device', 80),
    serial: clean(input.serial, 40),
    issue: requireText(input.issue, 'Reported issue', 300),
    accessories: clean(input.accessories, 120),
    status: 'Received',
    estimate,
    parts: [],
    labour: 0,
    total: estimate,
    paid: 0,
    notes: clean(input.notes, 400),
    createdAt: new Date().toISOString(),
    updatedAt: new Date().toISOString()
  };
  shop.jobs.unshift(job);
  return job;
}

function refreshJobTotal(job) {
  const parts = job.parts.reduce((sum, part) => sum + part.qty * part.price, 0);
  job.total = parts + job.labour;
}

export function addJobPart(shop, jobId, productId, qtyText) {
  const job = find(shop.jobs, jobId, 'Repair job');
  if (job.status === 'Delivered' || job.status === 'Cancelled') throw Error('Parts cannot be changed on a closed job.');
  const product = find(shop.products, productId, 'Product');
  const qty = Number(qtyText);
  if (!Number.isInteger(qty) || qty < 1) throw Error('Quantity must be a whole number of at least 1.');
  moveStock(shop, product, -qty, 'Repair part', job.number);
  const existing = job.parts.find(part => part.productId === product.id);
  if (existing) existing.qty += qty;
  else job.parts.push({productId: product.id, sku: product.sku, name: product.name, qty, price: product.price});
  refreshJobTotal(job);
  job.updatedAt = new Date().toISOString();
  return job;
}

export function setJobLabour(shop, jobId, labourText) {
  const job = find(shop.jobs, jobId, 'Repair job');
  if (job.status === 'Delivered' || job.status === 'Cancelled') throw Error('A closed job cannot be changed.');
  job.labour = labourText ? parseMoney(labourText) : 0;
  refreshJobTotal(job);
  if (job.paid > job.total) throw Error('Labour is below the amount already paid.');
  job.updatedAt = new Date().toISOString();
  return job;
}

export function setJobStatus(shop, jobId, status) {
  const job = find(shop.jobs, jobId, 'Repair job');
  if (job.status === 'Cancelled' || job.status === 'Delivered') throw Error('A closed job cannot change status.');
  if (status === 'Cancelled' && job.paid > 0) throw Error('Settle or refund recorded payments before cancelling this job.');
  if (status === 'Cancelled') {
    for (const part of job.parts) {
      const product = shop.products.find(entry => entry.id === part.productId);
      if (product) moveStock(shop, product, part.qty, 'Cancelled repair', job.number);
    }
    job.parts = [];
    refreshJobTotal(job);
  } else if (!JOB_FLOW.includes(status)) {
    throw Error('Unknown repair status.');
  } else {
    const current = JOB_FLOW.indexOf(job.status);
    const next = JOB_FLOW.indexOf(status);
    if (next < current) throw Error('Repair status can only move forward.');
  }
  job.status = status;
  job.updatedAt = new Date().toISOString();
  return job;
}

export function dashboardStats(shop, day = today()) {
  const month = day.slice(0, 7);
  const live = shop.invoices.filter(invoice => !invoice.voided);
  const salesToday = live.filter(invoice => invoice.date === day).reduce((sum, invoice) => sum + invoice.total, 0);
  const salesMonth = live.filter(invoice => invoice.date.startsWith(month)).reduce((sum, invoice) => sum + invoice.total, 0);
  const openJobs = shop.jobs.filter(job => job.status !== 'Delivered' && job.status !== 'Cancelled').length;
  const lowStock = shop.products.filter(product => product.stock <= product.reorder).length;
  const invoiceDue = live.reduce((sum, invoice) => sum + Math.max(0, invoice.total - invoice.paid), 0);
  const jobDue = shop.jobs.filter(job => job.status !== 'Cancelled').reduce((sum, job) => sum + Math.max(0, job.total - job.paid), 0);
  return {salesToday, salesMonth, openJobs, lowStock, outstanding: invoiceDue + jobDue, customers: shop.customers.length, products: shop.products.length};
}

export function salesReport(shop, from, to) {
  const rows = shop.invoices.filter(invoice => !invoice.voided && invoice.date >= from && invoice.date <= to);
  const total = rows.reduce((sum, invoice) => sum + invoice.total, 0);
  const collected = rows.reduce((sum, invoice) => sum + invoice.paid, 0);
  const products = new Map();
  for (const invoice of rows) {
    for (const item of invoice.items) {
      const current = products.get(item.sku) || {sku: item.sku, name: item.name, qty: 0, amount: 0};
      current.qty += item.qty;
      current.amount += item.qty * item.price;
      products.set(item.sku, current);
    }
  }
  return {rows, total, collected, products: [...products.values()].sort((a, b) => b.amount - a.amount)};
}

export function validateShop(data) {
  if (!data || data.version !== 1 || !data.settings || !Array.isArray(data.customers) || !Array.isArray(data.products) ||
      !Array.isArray(data.invoices) || !Array.isArray(data.jobs) || !Array.isArray(data.payments))
    throw Error('This file is not a Phoneway Shop backup.');
  return data;
}

export function sampleShop() {
  const shop = emptyShop();
  shop.settings.shopName = 'Phoneway Repair Desk';
  shop.settings.phone = '9876543210';
  shop.settings.address = 'Shop 12, Market Road';
  shop.settings.taxRate = 18;
  const customer = addCustomer(shop, {name: 'Asha Verma', phone: '9000000001', address: 'Civil Lines'});
  addCustomer(shop, {name: 'Rohit Singh', phone: '9000000002'});
  const screen = addProduct(shop, {sku: 'SCR-A15', name: 'A15 display', category: 'Parts', cost: '1800', price: '2499', stock: 6, reorder: 2});
  const battery = addProduct(shop, {sku: 'BAT-A15', name: 'A15 battery', category: 'Parts', cost: '650', price: '999', stock: 4, reorder: 2});
  addProduct(shop, {sku: 'CHG-20W', name: '20W charger', category: 'Accessories', cost: '280', price: '499', stock: 1, reorder: 3});
  recordSale(shop, {customerId: customer.id, items: [{productId: battery.id, qty: 1}], paid: '1178.82', method: 'UPI', discount: '0'});
  const job = createJob(shop, {customerId: customer.id, device: 'Galaxy A15', serial: '356789012345678', issue: 'Broken display', estimate: '3200'});
  addJobPart(shop, job.id, screen.id, 1);
  setJobLabour(shop, job.id, '700');
  setJobStatus(shop, job.id, 'Diagnosing');
  return shop;
}

function esc(value) {
  return String(value ?? '').replace(/[&<>"']/g, ch => ({'&': '&amp;', '<': '&lt;', '>': '&gt;', '"': '&quot;', "'": '&#39;'}[ch]));
}

function loadShop() {
  try {
    const raw = localStorage.getItem(STORE);
    if (!raw) return emptyShop();
    return validateShop(JSON.parse(raw));
  } catch {
    return emptyShop();
  }
}

function download(name, text, type) {
  const blob = new Blob([text], {type});
  const link = document.createElement('a');
  link.href = URL.createObjectURL(blob);
  link.download = name;
  document.body.append(link);
  link.click();
  link.remove();
  setTimeout(() => URL.revokeObjectURL(link.href), 30000);
}

export function initShop(root) {
  let shop = loadShop();
  let tab = 'dashboard';
  let query = '';
  let message = '';
  let error = '';
  let selectedJob = '';
  let reportFrom = today().slice(0, 8) + '01';
  let reportTo = today();

  const money = value => formatMoney(value, shop.settings.currency || '₹');
  const save = () => localStorage.setItem(STORE, JSON.stringify(shop));
  const customerOptions = selected => `<option value="">Walk-in customer</option>` + shop.customers.map(customer =>
    `<option value="${esc(customer.id)}"${customer.id === selected ? ' selected' : ''}>${esc(customer.name)}${customer.phone ? ' · ' + esc(customer.phone) : ''}</option>`).join('');
  const productOptions = () => shop.products.map(product =>
    `<option value="${esc(product.id)}">${esc(product.sku)} · ${esc(product.name)} · ${product.stock} ${esc(product.unit)}</option>`).join('');

  function setError(err) {
    error = err?.message || String(err);
    message = '';
    render();
  }

  function matches(text) {
    return !query || String(text).toLowerCase().includes(query);
  }

  function renderDashboard() {
    const stats = dashboardStats(shop);
    const low = shop.products.filter(product => product.stock <= product.reorder).slice(0, 6);
    return `<div class="shop-stats">
      <article><small>Sales today</small><b>${money(stats.salesToday)}</b></article>
      <article><small>Sales this month</small><b>${money(stats.salesMonth)}</b></article>
      <article><small>Open repairs</small><b>${stats.openJobs}</b></article>
      <article><small>Outstanding</small><b>${money(stats.outstanding)}</b></article>
      <article><small>Low stock</small><b>${stats.lowStock}</b></article>
      <article><small>Customers</small><b>${stats.customers}</b></article>
    </div>
    <div class="shop-split">
      <div><h2>Recent sales</h2>${table(['Invoice', 'Customer', 'Total', 'Status'], shop.invoices.slice(0, 6).map(invoice =>
        [esc(invoice.number), esc(invoice.customerName), money(invoice.total), esc(invoice.status)]))}</div>
      <div><h2>Open repairs</h2>${table(['Job', 'Device', 'Status', 'Due'], shop.jobs.filter(job => job.status !== 'Delivered' && job.status !== 'Cancelled').slice(0, 6).map(job =>
        [esc(job.number), esc(job.device), esc(job.status), money(Math.max(0, job.total - job.paid))]))}</div>
    </div>
    <h2>Low stock</h2>${low.length ? table(['SKU', 'Product', 'Stock', 'Reorder'], low.map(product => [esc(product.sku), esc(product.name), product.stock, product.reorder])) : '<p class="note">No product is at or below its reorder level.</p>'}`;
  }

  function table(headers, rows) {
    if (!rows.length) return '<p class="note">Nothing to show yet.</p>';
    return `<div class="shop-table-wrap"><table class="file-table"><thead><tr>${headers.map(header => `<th>${header}</th>`).join('')}</tr></thead><tbody>${
      rows.map(row => `<tr>${row.map(cell => `<td>${cell}</td>`).join('')}</tr>`).join('')
    }</tbody></table></div>`;
  }

  function renderCustomers() {
    const rows = shop.customers.filter(customer => matches(customer.name + ' ' + customer.phone + ' ' + customer.email));
    return `<form id="shop-customer" class="fields">
      <label>Name<input name="name" required maxlength="80"></label>
      <label>Phone<input name="phone" maxlength="30"></label>
      <label>Email<input name="email" maxlength="80"></label>
      <label>Address<input name="address" maxlength="200"></label>
      <label>Notes<input name="notes" maxlength="400"></label>
      <div><button class="primary" type="submit">Add customer</button></div>
    </form>
    ${table(['Name', 'Phone', 'Email', ''], rows.map(customer => [
      esc(customer.name), esc(customer.phone || '—'), esc(customer.email || '—'),
      `<button type="button" data-del-customer="${esc(customer.id)}">Delete</button>`
    ]))}`;
  }

  function renderInventory() {
    const rows = shop.products.filter(product => matches(product.sku + ' ' + product.name + ' ' + product.category));
    return `<form id="shop-product" class="fields">
      <label>SKU<input name="sku" required maxlength="40"></label>
      <label>Name<input name="name" required maxlength="80"></label>
      <label>Category<input name="category" maxlength="40" placeholder="Parts"></label>
      <label>Cost<input name="cost" inputmode="decimal" value="0"></label>
      <label>Selling price<input name="price" inputmode="decimal" required></label>
      <label>Opening stock<input name="stock" type="number" min="0" step="1" value="0"></label>
      <label>Reorder level<input name="reorder" type="number" min="0" step="1" value="2"></label>
      <label>Unit<input name="unit" maxlength="16" value="pcs"></label>
      <div><button class="primary" type="submit">Add product</button></div>
    </form>
    <form id="shop-stock" class="fields">
      <label>Product<select name="productId" required>${productOptions()}</select></label>
      <label>Stock change<input name="delta" type="number" step="1" required placeholder="+5 or -1"></label>
      <label>Reason<input name="reason" required maxlength="80" placeholder="Purchase, damage, count"></label>
      <div><button type="submit">Update stock</button></div>
    </form>
    ${table(['SKU', 'Product', 'Price', 'Stock', 'Status'], rows.map(product => [
      esc(product.sku), esc(product.name), money(product.price), product.stock + ' ' + esc(product.unit),
      product.stock <= product.reorder ? 'Low stock' : 'In stock'
    ]))}`;
  }

  function renderSales() {
    const rows = shop.invoices.filter(invoice => matches(invoice.number + ' ' + invoice.customerName + ' ' + invoice.status));
    return `<form id="shop-sale" class="shop-sale">
      <div class="fields">
        <label>Customer<select name="customerId">${customerOptions()}</select></label>
        <label>Product<select name="productId">${productOptions()}</select></label>
        <label>Quantity<input name="qty" type="number" min="1" step="1" value="1"></label>
        <label>Discount<input name="discount" inputmode="decimal" value="0"></label>
        <label>Amount paid<input name="paid" inputmode="decimal" value="0"></label>
        <label>Payment method<select name="method">${PAY_METHODS.map(method => `<option>${method}</option>`).join('')}</select></label>
        <label>Note<input name="note" maxlength="200"></label>
      </div>
      <div class="toolbar"><button type="button" id="shop-add-line">Add item</button><button class="primary" type="submit">Save sale</button></div>
      <div id="shop-cart" class="note">No items added.</div>
    </form>
    ${table(['Invoice', 'Date', 'Customer', 'Total', 'Due', 'Status', ''], rows.map(invoice => [
      esc(invoice.number), esc(invoice.date), esc(invoice.customerName), money(invoice.total),
      money(invoice.voided ? 0 : Math.max(0, invoice.total - invoice.paid)), esc(invoice.status),
      `<button type="button" data-print-invoice="${esc(invoice.id)}">Print</button>
       ${invoice.voided || invoice.paid >= invoice.total ? '' : `<button type="button" data-pay-invoice="${esc(invoice.id)}">Pay</button>`}
       ${invoice.voided ? '' : `<button type="button" data-void-invoice="${esc(invoice.id)}">Void</button>`}`
    ]))}`;
  }

  function renderJobs() {
    const rows = shop.jobs.filter(job => matches(job.number + ' ' + job.customerName + ' ' + job.device + ' ' + job.status));
    const job = shop.jobs.find(item => item.id === selectedJob) || rows[0];
    selectedJob = job?.id || '';
    return `<form id="shop-job" class="fields">
      <label>Customer<select name="customerId" required>${shop.customers.map(customer => `<option value="${esc(customer.id)}">${esc(customer.name)}</option>`).join('')}</select></label>
      <label>Device<input name="device" required maxlength="80" placeholder="Phone model"></label>
      <label>IMEI or serial<input name="serial" maxlength="40"></label>
      <label>Issue<input name="issue" required maxlength="300"></label>
      <label>Accessories<input name="accessories" maxlength="120" placeholder="Charger, SIM tray"></label>
      <label>Estimate<input name="estimate" inputmode="decimal" value="0"></label>
      <label>Notes<input name="notes" maxlength="400"></label>
      <div><button class="primary" type="submit">Create job card</button></div>
    </form>
    ${table(['Job', 'Customer', 'Device', 'Status', 'Due', ''], rows.map(item => [
      esc(item.number), esc(item.customerName), esc(item.device), esc(item.status),
      money(item.status === 'Cancelled' ? 0 : Math.max(0, item.total - item.paid)),
      `<button type="button" data-open-job="${esc(item.id)}">Open</button>`
    ]))}
    ${job ? `<div class="shop-job">
      <h2>${esc(job.number)} · ${esc(job.device)}</h2>
      <p>${esc(job.customerName)} · ${esc(job.issue)}</p>
      <p class="note">Status ${esc(job.status)} · Total ${money(job.total)} · Paid ${money(job.paid)} · Due ${money(Math.max(0, job.total - job.paid))}</p>
      <div class="toolbar">
        ${JOB_FLOW.filter(status => JOB_FLOW.indexOf(status) > JOB_FLOW.indexOf(job.status)).slice(0, 1).map(status =>
          `<button type="button" data-job-status="${status}">Mark ${status}</button>`).join('')}
        ${job.status !== 'Delivered' && job.status !== 'Cancelled' ? '<button type="button" data-job-status="Cancelled">Cancel job</button>' : ''}
        <button type="button" data-print-job="${esc(job.id)}">Print job card</button>
      </div>
      ${job.status !== 'Delivered' && job.status !== 'Cancelled' ? `<form id="shop-part" class="fields">
        <label>Part<select name="productId">${productOptions()}</select></label>
        <label>Quantity<input name="qty" type="number" min="1" value="1"></label>
        <label>Labour<input name="labour" inputmode="decimal" value="${(job.labour / 100).toFixed(2)}"></label>
        <div><button type="submit">Add part</button><button type="button" id="shop-labour">Save labour</button></div>
      </form>` : ''}
      ${job.status !== 'Cancelled' && job.paid < job.total ? `<form id="shop-job-pay" class="fields">
        <label>Payment<input name="amount" inputmode="decimal" required></label>
        <label>Method<select name="method">${PAY_METHODS.map(method => `<option>${method}</option>`).join('')}</select></label>
        <div><button type="submit">Record payment</button></div>
      </form>` : ''}
      ${table(['Part', 'Qty', 'Price'], job.parts.map(part => [esc(part.name), part.qty, money(part.price)]))}
    </div>` : '<p class="note">Create a customer before opening a repair job.</p>'}`;
  }

  function renderReports() {
    const report = salesReport(shop, reportFrom, reportTo);
    return `<form id="shop-report" class="fields">
      <label>From<input name="from" type="date" value="${esc(reportFrom)}"></label>
      <label>To<input name="to" type="date" value="${esc(reportTo)}"></label>
      <div><button class="primary" type="submit">Show report</button><button type="button" id="shop-csv">Export CSV</button></div>
    </form>
    <div class="shop-stats">
      <article><small>Invoices</small><b>${report.rows.length}</b></article>
      <article><small>Sales</small><b>${money(report.total)}</b></article>
      <article><small>Collected</small><b>${money(report.collected)}</b></article>
    </div>
    <h2>Products sold</h2>
    ${table(['SKU', 'Product', 'Qty', 'Amount'], report.products.map(item => [esc(item.sku), esc(item.name), item.qty, money(item.amount)]))}
    <h2>Invoices</h2>
    ${table(['Invoice', 'Date', 'Customer', 'Total', 'Paid'], report.rows.map(invoice => [esc(invoice.number), esc(invoice.date), esc(invoice.customerName), money(invoice.total), money(invoice.paid)]))}`;
  }

  function renderSettings() {
    const s = shop.settings;
    return `<form id="shop-settings" class="fields">
      <label>Shop name<input name="shopName" required maxlength="80" value="${esc(s.shopName)}"></label>
      <label>Phone<input name="phone" maxlength="30" value="${esc(s.phone)}"></label>
      <label>Address<input name="address" maxlength="200" value="${esc(s.address)}"></label>
      <label>Tax ID<input name="taxId" maxlength="30" value="${esc(s.taxId)}"></label>
      <label>Tax rate %<input name="taxRate" inputmode="decimal" value="${esc(s.taxRate)}"></label>
      <label>Currency symbol<input name="currency" maxlength="4" value="${esc(s.currency)}"></label>
      <label>Invoice prefix<input name="invoicePrefix" maxlength="8" value="${esc(s.invoicePrefix)}"></label>
      <label>Job prefix<input name="jobPrefix" maxlength="8" value="${esc(s.jobPrefix)}"></label>
      <div><button class="primary" type="submit">Save settings</button></div>
    </form>
    <div class="toolbar">
      <button type="button" id="shop-export">Export backup</button>
      <label class="button">Import backup<input id="shop-import" type="file" accept="application/json" hidden></label>
      <button type="button" id="shop-sample">Load sample shop</button>
      <button type="button" id="shop-clear">Clear shop data</button>
    </div>
    <p class="note">Shop records stay in this browser. Export a backup before clearing data or changing browsers.</p>`;
  }

  function render() {
    const tabs = [['dashboard', 'Dashboard'], ['sales', 'Sales'], ['jobs', 'Repairs'], ['inventory', 'Inventory'], ['customers', 'Customers'], ['reports', 'Reports'], ['settings', 'Settings']];
    const body = {dashboard: renderDashboard, sales: renderSales, jobs: renderJobs, inventory: renderInventory, customers: renderCustomers, reports: renderReports, settings: renderSettings}[tab]();
    root.innerHTML = `<div class="shop-head">
      <div><strong>${esc(shop.settings.shopName)}</strong><div class="note">Local shop records for sales, stock and repairs.</div></div>
      <input id="shop-search" type="search" placeholder="Search this view" value="${esc(query)}" aria-label="Search shop records">
    </div>
    <div class="cats" role="tablist">${tabs.map(([id, label]) => `<button type="button" data-tab="${id}" aria-pressed="${tab === id}">${label}</button>`).join('')}</div>
    ${error ? `<p class="alert" id="shop-error">${esc(error)}</p>` : ''}
    ${message ? `<p class="note" id="shop-message">${esc(message)}</p>` : ''}
    ${body}
    <div id="shop-print" hidden></div>`;
    bind();
  }

  function formData(form) {
    return Object.fromEntries(new FormData(form).entries());
  }

  let cart = [];

  function paintCart() {
    const box = root.querySelector('#shop-cart');
    if (!box) return;
    if (!cart.length) { box.textContent = 'No items added.'; return; }
    const totals = invoiceTotals(cart.map(item => ({qty: item.qty, price: item.price})), 0, 0);
    box.innerHTML = cart.map((item, index) => `<div>${esc(item.name)} × ${item.qty} · ${money(item.qty * item.price)} <button type="button" data-remove-line="${index}">Remove</button></div>`).join('') +
      `<b>Subtotal ${money(totals.subtotal)}</b>`;
  }

  function printHtml(title, body) {
    const area = root.querySelector('#shop-print');
    area.hidden = false;
    area.innerHTML = `<h1>${esc(shop.settings.shopName)}</h1><p>${esc(shop.settings.address)} ${esc(shop.settings.phone)}</p><h2>${esc(title)}</h2>${body}`;
    window.print();
    area.hidden = true;
  }

  function bind() {
    root.querySelectorAll('[data-tab]').forEach(button => button.onclick = () => { tab = button.dataset.tab; error = ''; message = ''; render(); });
    const search = root.querySelector('#shop-search');
    if (search) search.oninput = () => {
      query = search.value.trim().toLowerCase();
      const pos = search.selectionStart;
      render();
      const next = root.querySelector('#shop-search');
      next.focus();
      next.setSelectionRange(pos, pos);
    };

    const customerForm = root.querySelector('#shop-customer');
    if (customerForm) customerForm.onsubmit = event => {
      event.preventDefault();
      try { addCustomer(shop, formData(customerForm)); save(); message = 'Customer saved.'; error = ''; render(); }
      catch (err) { setError(err); }
    };
    root.querySelectorAll('[data-del-customer]').forEach(button => button.onclick = () => {
      try { deleteCustomer(shop, button.dataset.delCustomer); save(); message = 'Customer deleted.'; error = ''; render(); }
      catch (err) { setError(err); }
    });

    const productForm = root.querySelector('#shop-product');
    if (productForm) productForm.onsubmit = event => {
      event.preventDefault();
      try { addProduct(shop, formData(productForm)); save(); message = 'Product saved.'; error = ''; render(); }
      catch (err) { setError(err); }
    };
    const stockForm = root.querySelector('#shop-stock');
    if (stockForm) stockForm.onsubmit = event => {
      event.preventDefault();
      const data = formData(stockForm);
      try { adjustStock(shop, data.productId, data.delta, data.reason); save(); message = 'Stock updated.'; error = ''; render(); }
      catch (err) { setError(err); }
    };

    const saleForm = root.querySelector('#shop-sale');
    if (saleForm) {
      paintCart();
      root.querySelector('#shop-add-line').onclick = () => {
        try {
          const data = formData(saleForm);
          const product = find(shop.products, data.productId, 'Product');
          const qty = Number(data.qty);
          if (!Number.isInteger(qty) || qty < 1) throw Error('Quantity must be a whole number of at least 1.');
          const existing = cart.find(item => item.productId === product.id);
          const nextQty = (existing?.qty || 0) + qty;
          if (nextQty > product.stock) throw Error(product.name + ' has only ' + product.stock + ' in stock.');
          if (existing) existing.qty = nextQty;
          else cart.push({productId: product.id, name: product.name, qty, price: product.price});
          error = '';
          paintCart();
        } catch (err) { setError(err); }
      };
      saleForm.onsubmit = event => {
        event.preventDefault();
        const data = formData(saleForm);
        try {
          const invoice = recordSale(shop, {...data, items: cart});
          cart = [];
          save();
          message = invoice.number + ' saved.';
          error = '';
          render();
        } catch (err) { setError(err); }
      };
      root.querySelectorAll('[data-remove-line]').forEach(button => button.onclick = () => {
        cart.splice(Number(button.dataset.removeLine), 1);
        paintCart();
      });
    }
    root.querySelectorAll('[data-print-invoice]').forEach(button => button.onclick = () => {
      const invoice = find(shop.invoices, button.dataset.printInvoice, 'Invoice');
      printHtml(invoice.number, `<p>${esc(invoice.customerName)} · ${esc(invoice.date)}</p>` +
        table(['Item', 'Qty', 'Price', 'Amount'], invoice.items.map(item => [esc(item.name), item.qty, money(item.price), money(item.qty * item.price)])) +
        `<p>Subtotal ${money(invoice.subtotal)}<br>Discount ${money(invoice.discount)}<br>Tax ${money(invoice.tax)}<br><b>Total ${money(invoice.total)}</b><br>Paid ${money(invoice.paid)}</p>`);
    });
    root.querySelectorAll('[data-void-invoice]').forEach(button => button.onclick = () => {
      if (!confirm('Void this sale and return its items to stock?')) return;
      try { voidSale(shop, button.dataset.voidInvoice); save(); message = 'Sale voided.'; error = ''; render(); }
      catch (err) { setError(err); }
    });
    root.querySelectorAll('[data-pay-invoice]').forEach(button => button.onclick = () => {
      const invoice = find(shop.invoices, button.dataset.payInvoice, 'Invoice');
      const amount = prompt('Payment amount', ((invoice.total - invoice.paid) / 100).toFixed(2));
      if (amount == null) return;
      try { addPayment(shop, {invoiceId: invoice.id, amount, method: 'Cash'}); save(); message = 'Payment recorded.'; error = ''; render(); }
      catch (err) { setError(err); }
    });

    const jobForm = root.querySelector('#shop-job');
    if (jobForm) jobForm.onsubmit = event => {
      event.preventDefault();
      try {
        const job = createJob(shop, formData(jobForm));
        selectedJob = job.id;
        save();
        message = job.number + ' created.';
        error = '';
        render();
      } catch (err) { setError(err); }
    };
    root.querySelectorAll('[data-open-job]').forEach(button => button.onclick = () => { selectedJob = button.dataset.openJob; render(); });
    root.querySelectorAll('[data-job-status]').forEach(button => button.onclick = () => {
      try { setJobStatus(shop, selectedJob, button.dataset.jobStatus); save(); message = 'Job status updated.'; error = ''; render(); }
      catch (err) { setError(err); }
    });
    const partForm = root.querySelector('#shop-part');
    if (partForm) partForm.onsubmit = event => {
      event.preventDefault();
      const data = formData(partForm);
      try { addJobPart(shop, selectedJob, data.productId, data.qty); save(); message = 'Part added.'; error = ''; render(); }
      catch (err) { setError(err); }
    };
    const labourButton = root.querySelector('#shop-labour');
    if (labourButton) labourButton.onclick = () => {
      try { setJobLabour(shop, selectedJob, partForm.labour.value); save(); message = 'Labour saved.'; error = ''; render(); }
      catch (err) { setError(err); }
    };
    const jobPay = root.querySelector('#shop-job-pay');
    if (jobPay) jobPay.onsubmit = event => {
      event.preventDefault();
      try { addPayment(shop, {...formData(jobPay), jobId: selectedJob}); save(); message = 'Payment recorded.'; error = ''; render(); }
      catch (err) { setError(err); }
    };
    root.querySelectorAll('[data-print-job]').forEach(button => button.onclick = () => {
      const job = find(shop.jobs, button.dataset.printJob, 'Repair job');
      printHtml(job.number, `<p>${esc(job.customerName)} · ${esc(job.customerPhone)}</p><p>${esc(job.device)} ${esc(job.serial)}</p><p>${esc(job.issue)}</p><p>Status ${esc(job.status)}</p><p>Total ${money(job.total)} · Paid ${money(job.paid)}</p>`);
    });

    const reportForm = root.querySelector('#shop-report');
    if (reportForm) reportForm.onsubmit = event => {
      event.preventDefault();
      const data = formData(reportForm);
      reportFrom = data.from;
      reportTo = data.to;
      render();
    };
    const csv = root.querySelector('#shop-csv');
    if (csv) csv.onclick = () => {
      const report = salesReport(shop, reportFrom, reportTo);
      const lines = ['Invoice,Date,Customer,Total,Paid,Status', ...report.rows.map(invoice =>
        [invoice.number, invoice.date, invoice.customerName, (invoice.total / 100).toFixed(2), (invoice.paid / 100).toFixed(2), invoice.status].map(value => '"' + String(value).replace(/"/g, '""') + '"').join(','))];
      download('shop-sales.csv', lines.join('\n'), 'text/csv');
    };

    const settingsForm = root.querySelector('#shop-settings');
    if (settingsForm) settingsForm.onsubmit = event => {
      event.preventDefault();
      const data = formData(settingsForm);
      try {
        const taxRate = Number(data.taxRate);
        if (!Number.isFinite(taxRate) || taxRate < 0 || taxRate > 100) throw Error('Tax rate must be between 0 and 100.');
        shop.settings = {
          shopName: requireText(data.shopName, 'Shop name', 80),
          phone: clean(data.phone, 30),
          address: clean(data.address, 200),
          taxId: clean(data.taxId, 30),
          taxRate,
          currency: clean(data.currency, 4) || '₹',
          invoicePrefix: requireText(data.invoicePrefix, 'Invoice prefix', 8).toUpperCase(),
          jobPrefix: requireText(data.jobPrefix, 'Job prefix', 8).toUpperCase()
        };
        save();
        message = 'Settings saved.';
        error = '';
        render();
      } catch (err) { setError(err); }
    };
    const exportButton = root.querySelector('#shop-export');
    if (exportButton) exportButton.onclick = () => download('phoneway-shop-backup.json', JSON.stringify(shop, null, 2), 'application/json');
    const importInput = root.querySelector('#shop-import');
    if (importInput) importInput.onchange = async () => {
      try {
        const file = importInput.files[0];
        if (!file) return;
        shop = validateShop(JSON.parse(await file.text()));
        save();
        message = 'Backup imported.';
        error = '';
        render();
      } catch (err) { setError(err); }
    };
    const sample = root.querySelector('#shop-sample');
    if (sample) sample.onclick = () => {
      if (!confirm('Replace the current shop records with sample data?')) return;
      shop = sampleShop();
      save();
      message = 'Sample shop loaded.';
      error = '';
      tab = 'dashboard';
      render();
    };
    const clear = root.querySelector('#shop-clear');
    if (clear) clear.onclick = () => {
      if (!confirm('Clear all shop records from this browser?')) return;
      shop = emptyShop();
      cart = [];
      save();
      message = 'Shop data cleared.';
      error = '';
      render();
    };
  }

  render();
}
