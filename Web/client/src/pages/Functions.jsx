import React from 'react';
import { Link, useSearchParams } from 'react-router-dom';
import { useApi, useDebounced } from '../hooks.js';
import { Badge, ErrorBox, Loading, Pager } from '../components.jsx';
import CategoryNav from '../components/CategoryNav.jsx';

const LIMIT = 50;

export default function Functions() {
  // the filters live in the URL so a filtered list can be bookmarked or shared
  const [params, setParams] = useSearchParams();
  const q = params.get('q') || '';
  const kind = params.get('kind') || '';
  const category = params.get('category') || '';
  const refType = params.get('refType') || '';
  const offset = Number(params.get('offset') || 0);
  const set = (patch) => {
    const next = new URLSearchParams(params);
    Object.entries({ offset: '', ...patch }).forEach(([k, v]) => (v ? next.set(k, v) : next.delete(k)));
    setParams(next, { replace: true });
  };

  const dq = useDebounced(q);
  const refTypes = useApi('ref-types');
  const { data, error, loading } = useApi('functions', { q: dq, kind, category, refType, limit: LIMIT, offset });

  return (
    <div className="with-nav">
      <CategoryNav selected={category} onSelect={c => set({ category: c })} />
      <div className="with-nav-body">
      <h1>Commands</h1>
      <div className="filters">
        <input value={q} onChange={e => set({ q: e.target.value })} placeholder="Filter by name or description" />
        <select value={kind} onChange={e => set({ kind: e.target.value, refType: e.target.value === 'global' ? '' : refType })}>
          <option value="">All kinds</option>
          <option value="global">Global functions</option>
          <option value="object">Object methods</option>
        </select>
        <select value={refType} onChange={e => set({ refType: e.target.value, kind: e.target.value ? 'object' : kind })}>
          <option value="">All object types</option>
          {(refTypes.data || []).map(t => <option key={t.name} value={t.name}>{t.name} ({t.count})</option>)}
        </select>
      </div>
      {error && <ErrorBox message={error} />}
      {loading && !data && <Loading />}
      {data && (
        <>
          <table>
            <thead><tr><th>Command</th><th>Called on</th><th>Description</th></tr></thead>
            <tbody>
              {data.items.map(f => (
                <tr key={f.id}>
                  <td><Link to={`/functions/${f.id}`}><code>{f.signature}</code></Link></td>
                  <td>{f.refTypes.length ? f.refTypes.map(t => <Badge key={t} kind="object">{t}</Badge>) : <Badge kind="global">{f.group}</Badge>}</td>
                  <td className="muted">{f.description}</td>
                </tr>
              ))}
              {!data.items.length && <tr><td colSpan="3" className="muted">Nothing matches.</td></tr>}
            </tbody>
          </table>
          <Pager total={data.total} limit={data.limit} offset={data.offset} onChange={o => set({ offset: String(o) })} />
        </>
      )}
      </div>
    </div>
  );
}
