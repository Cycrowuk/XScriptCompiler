import { useEffect, useState } from 'react';
import { api } from './api.js';

/** Load data from the API; reloads whenever path or params change. Returns { data, error, loading }. */
export function useApi(path, params = {}) {
  const [state, setState] = useState({ data: null, error: null, loading: true });
  const key = path + JSON.stringify(params);
  useEffect(() => {
    let cancelled = false;
    setState(s => ({ ...s, loading: true }));
    api(path, params)
      .then(data => !cancelled && setState({ data, error: null, loading: false }))
      .catch(error => !cancelled && setState({ data: null, error: error.message, loading: false }));
    return () => { cancelled = true; };
    // eslint-disable-next-line react-hooks/exhaustive-deps
  }, [key]);
  return state;
}

/** Returns `value` only after it has stopped changing for `ms` — used to avoid a request per keystroke. */
export function useDebounced(value, ms = 250) {
  const [v, setV] = useState(value);
  useEffect(() => { const t = setTimeout(() => setV(value), ms); return () => clearTimeout(t); }, [value, ms]);
  return v;
}
