import React from 'react';
import { Link, useParams } from 'react-router-dom';
import { useApi } from '../hooks.js';
import { Badge, Code, ErrorBox, Loading } from '../components.jsx';

export default function FunctionDetail() {
  const { id } = useParams();
  const { data: f, error, loading } = useApi(`functions/${id}`);
  if (loading) return <Loading />;
  if (error) return <ErrorBox message={error} />;
  return (
    <>
      <p><Link to="/functions">← All commands</Link></p>
      <h1>{f.name} <Badge kind={f.kind}>{f.kind === 'object' ? 'object method' : 'global'}</Badge></h1>
      <p>{f.description}</p>
      <Code>{f.signature}</Code>

      <h2>Details</h2>
      <table className="kv">
        <tbody>
          {f.refTypes.length > 0 && <tr><th>Called on</th><td>{f.refTypes.join(', ')}</td></tr>}
          <tr><th>Returns</th><td>{f.returnTypes.length ? f.returnTypes.join(' | ') : '—'} <span className="muted">({f.returnLabel})</span></td></tr>
          {f.namespaces.length > 0 && <tr><th>Namespace</th><td>{f.namespaces.map(n => <code key={n.namespace + n.alias}>{n.namespace}::{n.alias} </code>)}</td></tr>}
          {f.aliases.length > 0 && <tr><th>Aliases</th><td>{f.aliases.map(a => <code key={a}>{a} </code>)}</td></tr>}
          {f.commandText && <tr><th>In-game text</th><td><code>{f.commandText}</code></td></tr>}
          {f.categories.length > 0 && (
            <tr><th>Category</th><td>{f.categories.map((path, i) => (
              <div key={i}>{path.map((c, j) => (
                <React.Fragment key={c.id}>{j > 0 && ' › '}<Link to={`/functions?category=${c.id}`}>{c.name}</Link></React.Fragment>
              ))}</div>
            ))}</td></tr>
          )}
          <tr><th>Command ID</th><td>{f.id}</td></tr>
          {f.allowNull && <tr><th>Notes</th><td>Accepts <code>null</code> as the object</td></tr>}
        </tbody>
      </table>

      {f.args.length > 0 && (
        <>
          <h2>Parameters</h2>
          <table>
            <thead><tr><th>#</th><th>Name</th><th>Description</th><th>Accepts</th></tr></thead>
            <tbody>
              {f.args.map(a => (
                <tr key={a.index}>
                  <td>{a.index}</td>
                  <td><code>{a.paramName}</code></td>
                  <td>{a.argDescription || <span className="muted">{a.description}</span>}
                    {a.constGroup && <> · constants: <Link to={`/constants?group=${encodeURIComponent(a.constGroup)}`}>{a.constGroup}</Link></>}</td>
                  <td className="muted">{a.name}{a.types.length ? ` (${a.types.join(', ')})` : ''}</td>
                </tr>
              ))}
            </tbody>
          </table>
        </>
      )}

      {f.example && (<><h2>Example</h2><Code>{f.example}</Code></>)}

      {f.sameName.length > 0 && (
        <>
          <h2>Same name</h2>
          <ul>{f.sameName.map(o => <li key={o.id}><Link to={`/functions/${o.id}`}>{o.signature}</Link></li>)}</ul>
        </>
      )}
    </>
  );
}
