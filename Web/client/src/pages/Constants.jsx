import React from 'react';
import { useSearchParams } from 'react-router-dom';
import { useApi, useDebounced } from '../hooks.js';
import { ErrorBox, Loading, Pager } from '../components.jsx';

const LIMIT = 100;

export default function Constants() {
  const [params, setParams] = useSearchParams();
  const q = params.get('q') || '';
  const group = params.get('group') || '';
  const offset = Number(params.get('offset') || 0);
  const set = patch => {
    const next = new URLSearchParams(params);
    Object.entries({ offset: '', ...patch }).forEach(([k, v]) => (v ? next.set(k, v) : next.delete(k)));
    setParams(next, { replace: true });
  };
  const dq = useDebounced(q);
  const groups = useApi('constant-groups');
  const { data, error, loading } = useApi('constants', { q: dq, group, limit: LIMIT, offset });
  const current = (groups.data || []).find(g => g.name === group);

  return (
    <>
      <h1>Constants</h1>
      <div className="filters">
        <input value={q} onChange={e => set({ q: e.target.value })} placeholder="Filter constants" />
        <select value={group} onChange={e => set({ group: e.target.value })}>
          <option value="">All groups</option>
          {(groups.data || []).map(g => <option key={g.name} value={g.name}>{g.name} ({g.count})</option>)}
        </select>
      </div>
      {current && <p className="muted">{current.description}</p>}
      {error && <ErrorBox message={error} />}
      {loading && !data && <Loading />}
      {data && (
        <>
          <table>
            <thead><tr><th>Name</th><th>Value</th><th>Type</th><th>Group</th><th>Description</th></tr></thead>
            <tbody>
              {data.items.map(c => (
                <tr key={c.id}>
                  <td><code>{c.name}</code></td><td>{String(c.value)}</td><td>{c.type}</td>
                  <td className="muted">{c.group}</td><td className="muted">{c.description}</td>
                </tr>
              ))}
            </tbody>
          </table>
          <Pager total={data.total} limit={data.limit} offset={data.offset} onChange={o => set({ offset: String(o) })} />
        </>
      )}
    </>
  );
}
