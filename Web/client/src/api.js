// Thin wrapper around fetch. All data comes from the Express API under /api.
export async function api(path, params = {}) {
  const qs = new URLSearchParams(Object.entries(params).filter(([, v]) => v !== '' && v != null)).toString();
  const res = await fetch(`${import.meta.env.BASE_URL}api/${path}${qs ? `?${qs}` : ''}`);
  if (!res.ok) throw new Error((await res.json().catch(() => ({}))).error || res.statusText);
  return res.json();
}
