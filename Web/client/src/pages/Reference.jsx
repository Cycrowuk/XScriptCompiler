import React from 'react';
import { NavLink, useParams, useSearchParams } from 'react-router-dom';
import { useApi } from '../hooks.js';
import { ErrorBox, Loading } from '../components.jsx';

// Each section = { label, endpoint, columns } — add a new entry here to add a page for another API list.
const SECTIONS = {
  properties: {
    label: 'Properties', endpoint: 'properties',
    columns: [['Property', p => <code>{p.name}</code>], ['Type', p => p.type], ['Read / write', p => (p.setter ? 'read / write' : 'read only')], ['Description', p => p.description]],
  },
  datatypes: {
    label: 'Data types', endpoint: 'datatypes',
    columns: [['Name', d => <code>{d.code}</code>], ['Title', d => d.name], ['Object', d => (d.isObject ? 'yes' : '')], ['Description', d => d.description]],
  },
  scripts: {
    label: 'Scripts', endpoint: 'scripts', paged: true,
    columns: [['Script', s => <><code>{s.name}</code>{s.fromXs && <img className="xs-flag" src={`${import.meta.env.BASE_URL}xs-32.png`} width="16" height="16" alt=".xs" title="Defined from an .xs source file" />}</>], ['Description', s => s.description || ''], ['Arguments', s => s.args.map(a => `${a.argName || a.name}: ${a.name}`).join(', ')], ['Returns', s => s.returnTypes.join(' | ')]],
  },
  wares: {
    label: 'Wares', endpoint: 'wares', paged: true,
    columns: [['Code', w => <code>{w.code}</code>], ['Name', w => w.name], ['Description', w => w.description]],
  },
  macros: {
    label: 'Macros', endpoint: 'macros',
    columns: [['Macro', m => <code>{m.name}({m.args.join(', ')})</code>], ['Block', m => (m.hasBlock ? 'yes' : '')]],
  },
  parametertypes: {
    label: 'Parameter types', endpoint: 'parameter-types',
    columns: [['Code', p => <code>{p.code}</code>], ['Name', p => p.name], ['Accepts', p => p.flags.join(', ')], ['Description', p => p.description]],
  },
};

export default function Reference() {
  const { section = 'properties' } = useParams();
  const def = SECTIONS[section];
  return (
    <>
      <h1>Reference</h1>
      <div className="tabs">
        {Object.entries(SECTIONS).map(([key, s]) => <NavLink key={key} to={`/reference/${key}`}>{s.label}</NavLink>)}
      </div>
      {/* key = section: React makes a fresh component per tab, so one tab never renders another tab's data */}
      {def ? <Section key={section} def={def} /> : <p>Unknown section.</p>}
    </>
  );
}

function Section({ def }) {
  const [params, setParams] = useSearchParams();
  const q = params.get('q') || '';
  const isScripts = def.endpoint === 'scripts';
  const showInternal = params.get('internal') !== '0';
  const { data, error, loading } = useApi(def.endpoint, def.paged ? { q, limit: isScripts ? 5000 : 500, ...(isScripts && !showInternal ? { internal: 0 } : {}) } : { q });
  const rows = data ? (Array.isArray(data) ? data : data.items) : [];
  // lists that are not filtered by the server are filtered here
  const shown = def.paged || !q ? rows : rows.filter(r => JSON.stringify(r).toLowerCase().includes(q.toLowerCase()));

  return (
    <>
      <div className="filters">
        <input value={q} onChange={e => { const n = new URLSearchParams(params); e.target.value ? n.set('q', e.target.value) : n.delete('q'); setParams(n, { replace: true }); }} placeholder={`Filter ${def.label.toLowerCase()}`} />
        {isScripts && (
          <label className="check">
            <input type="checkbox" checked={showInternal} onChange={e => { const n = new URLSearchParams(params); e.target.checked ? n.delete('internal') : n.set('internal', '0'); setParams(n, { replace: true }); }} />
            Show internal scripts (<code>!</code>)
          </label>
        )}
      </div>
      {error && <ErrorBox message={error} />}
      {loading && !data && <Loading />}
      {data && (
        <>
          <p className="muted">{shown.length.toLocaleString()} shown{def.paged && data.total > shown.length ? ` of ${data.total.toLocaleString()} — refine the filter to see more` : ''}</p>
          <table>
            <thead><tr>{def.columns.map(([h]) => <th key={h}>{h}</th>)}</tr></thead>
            <tbody>
              {shown.slice(0, 5000).map((r, i) => <tr key={i}>{def.columns.map(([h, render]) => <td key={h}>{render(r)}</td>)}</tr>)}
            </tbody>
          </table>
        </>
      )}
    </>
  );
}
