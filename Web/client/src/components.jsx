import React from 'react';

export const Loading = () => <p className="muted">Loading…</p>;
export const ErrorBox = ({ message }) => <div className="error">{message}</div>;

/** "Showing 1–50 of 2,482" with previous / next buttons. */
export function Pager({ total, limit, offset, onChange }) {
  const from = total ? offset + 1 : 0;
  const to = Math.min(offset + limit, total);
  return (
    <div className="pager">
      <button disabled={offset <= 0} onClick={() => onChange(Math.max(offset - limit, 0))}>← Previous</button>
      <span className="muted">Showing {from.toLocaleString()}–{to.toLocaleString()} of {total.toLocaleString()}</span>
      <button disabled={offset + limit >= total} onClick={() => onChange(offset + limit)}>Next →</button>
    </div>
  );
}

export const Badge = ({ children, kind }) => <span className={`badge ${kind || ''}`}>{children}</span>;

/** Syntax-highlight-lite for XScript examples: just variables, strings and numbers. */
export function Code({ children }) {
  if (!children) return null;
  const parts = String(children).split(/(\$[\w.]+|"[^"]*"|\b\d+\b)/g);
  return (
    <pre className="code">
      {parts.map((p, i) =>
        /^\$/.test(p) ? <span key={i} className="c-var">{p}</span> :
        /^"/.test(p) ? <span key={i} className="c-str">{p}</span> :
        /^\d+$/.test(p) ? <span key={i} className="c-num">{p}</span> : p)}
    </pre>
  );
}
