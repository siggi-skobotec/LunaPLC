// SPDX-License-Identifier: Apache-2.0
// Add a catalog and its language code here to support another language.
const supported = ['en', 'de'];
export const language = (navigator.languages || [navigator.language])
  .map(value => value.toLowerCase().split('-')[0])
  .find(value => supported.includes(value)) || 'en';
export const locale = language === 'de' ? 'de-DE' : 'en-US';
let catalogs = {}, reverse = new Map();
export const ready = Promise.all(supported.map(async code => {
  const response = await fetch('/locales/' + code + '.json', {cache: 'no-store'});
  if (!response.ok) throw new Error('Translation catalog unavailable: ' + code);
  catalogs[code] = await response.json();
})).then(() => {
  for (const catalog of Object.values(catalogs)) {
    for (const [key, value] of Object.entries(catalog)) reverse.set(value, key);
  }
  document.documentElement.lang = language;
});
export function tr(key, values = {}) {
  return (catalogs[language]?.[key] ?? catalogs.en?.[key] ?? key)
    .replace(/\{(\w+)\}/g, (match, name) => values[name] ?? match);
}
// Device logs, identifiers and unknown technical errors remain verbatim.
export function message(value) {
  return reverse.has(value) ? tr(reverse.get(value)) : value;
}
export function translate(root) {
  for (const element of root.querySelectorAll('[data-i18n]')) {
    element.textContent = tr(element.dataset.i18n);
  }
  for (const attribute of ['title', 'aria-label']) {
    for (const element of root.querySelectorAll('[data-i18n-' + attribute + ']')) {
      element.setAttribute(attribute, tr(element.getAttribute('data-i18n-' + attribute)));
    }
  }
}
