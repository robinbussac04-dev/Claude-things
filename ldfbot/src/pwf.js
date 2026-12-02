import { createRequire } from 'node:module';
const require = createRequire(import.meta.url);

// Map of productName -> { client: PWFLicense, label: string }
const products = new Map();

function makeClient(secret) {
  const PWFLicense = require('./vendor/pwf-license.js');
  const saved = process.env.PWF_APP_SECRET;
  process.env.PWF_APP_SECRET = secret;
  const c = new PWFLicense();
  process.env.PWF_APP_SECRET = saved ?? '';
  return c;
}

export function initPWF() {
  products.clear();

  // New multi-product scheme:
  //   PWF_PRODUCTS=product1,product2
  //   PWF_APP_SECRET_PRODUCT1=xxx (name uppercased, non-alphanum -> _)
  //   PWF_APP_LABEL_PRODUCT1=Displayed Label (optional)
  const list = String(process.env.PWF_PRODUCTS ?? '')
    .split(',')
    .map((s) => s.trim())
    .filter(Boolean);

  for (const name of list) {
    const envKey = name.toUpperCase().replace(/[^A-Z0-9]/g, '_');
    const secret = process.env[`PWF_APP_SECRET_${envKey}`];
    const label = process.env[`PWF_APP_LABEL_${envKey}`] || name;
    if (!secret) {
      console.warn(`[pwf] product "${name}" skipped — PWF_APP_SECRET_${envKey} is empty`);
      continue;
    }
    products.set(name, { client: makeClient(secret), label });
  }

  // Backward compat: single PWF_APP_SECRET becomes product "default"
  if (products.size === 0 && process.env.PWF_APP_SECRET) {
    products.set('default', {
      client: makeClient(process.env.PWF_APP_SECRET),
      label: process.env.PWF_APP_LABEL_DEFAULT || 'LDF Devs',
    });
  }

  if (products.size === 0) {
    console.warn('[pwf] no product configured — redeem/HWID reset disabled');
    return null;
  }
  console.log(
    `[pwf] initialized ${products.size} product(s): ${[...products.keys()].join(', ')}`
  );
  return products;
}

export function getPWF() {
  return products.size > 0 ? products : null;
}

export function listProducts() {
  return [...products.entries()].map(([name, info]) => ({ name, label: info.label }));
}

/**
 * Try to check a key against every product until one succeeds.
 * Returns { ...result, _product: 'productName' } on match, or { success:false, _product:null } on none.
 */
export async function checkKey(key, productName = null) {
  if (products.size === 0) throw new Error('PWF not initialized');
  if (productName) {
    const info = products.get(productName);
    if (!info) throw new Error(`Unknown PWF product: ${productName}`);
    const r = await info.client.checkKey(key);
    return { ...(r || {}), _product: productName, _label: info.label };
  }
  let firstReply = null;
  for (const [name, info] of products) {
    try {
      const r = await info.client.checkKey(key);
      if (r && r.success) return { ...r, _product: name, _label: info.label };
      if (!firstReply) firstReply = { ...(r || {}), _product: null };
    } catch (e) {
      if (!firstReply) firstReply = { success: false, error: e.message, _product: null };
    }
  }
  return firstReply ?? { success: false, _product: null };
}

export async function requestHwidReset(key, productName, reason = 'Discord user requested HWID reset') {
  if (products.size === 0) throw new Error('PWF not initialized');
  // If we know the product, use its client; otherwise try each until one accepts.
  const candidates = productName
    ? (products.has(productName) ? [[productName, products.get(productName)]] : [])
    : [...products.entries()];
  if (candidates.length === 0) throw new Error(`No PWF product to try for reset`);

  let lastErr = null;
  for (const [name, info] of candidates) {
    try {
      info.client.licenseKey = key;
      const r = await info.client.requestHwidReset(reason);
      if (r && (r.success === true || r.status === 'ok' || r.status === 'success')) {
        return { ...r, _product: name, _label: info.label };
      }
      lastErr = { ...(r || {}), _product: name };
    } catch (e) {
      lastErr = { success: false, error: e.message, _product: name };
    }
  }
  return lastErr ?? { success: false, _product: null };
}
