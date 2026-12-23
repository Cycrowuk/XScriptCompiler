import React, { useEffect, useState } from 'react';
import { useApi } from '../hooks.js';

// ids of `id` and every ancestor, so the selected category is always visible
function pathTo(nodes, id, trail = []) {
  for (const n of nodes) {
    if (n.id === id) return [...trail, n.id];
    const found = pathTo(n.children, id, [...trail, n.id]);
    if (found) return found;
  }
  return null;
}

function Node({ node, selected, open, toggle, select, depth }) {
  const hasChildren = node.children.length > 0;
  const isOpen = open.has(node.id);
  return (
    <>
      <div className={`cat-row ${selected === node.id ? 'active' : ''}`} style={{ paddingLeft: 8 + depth * 14 }}>
        <span className="cat-arrow" onClick={() => hasChildren && toggle(node.id)}>{hasChildren ? (isOpen ? '▾' : '▸') : ''}</span>
        <span className="cat-name" onClick={() => { select(node.id); if (hasChildren && !isOpen) toggle(node.id); }}>{node.name}</span>
        <span className="cat-count">{node.count}</span>
      </div>
      {hasChildren && isOpen && node.children.map(c => (
        <Node key={c.id} node={c} selected={selected} open={open} toggle={toggle} select={select} depth={depth + 1} />
      ))}
    </>
  );
}

/** Left-hand list of command categories ("All commands" on top). `selected` is a category id, '_none', or ''. */
export default function CategoryNav({ selected, onSelect }) {
  const { data } = useApi('categories');
  const [open, setOpen] = useState(new Set());

  // open the branch that contains the selected category (e.g. when arriving from a link)
  useEffect(() => {
    if (data && selected) {
      const p = pathTo(data.tree, selected);
      if (p) setOpen(prev => new Set([...prev, ...p.slice(0, -1)]));
    }
  }, [data, selected]);

  if (!data) return <aside className="cat-nav muted">Loading…</aside>;
  const toggle = id => setOpen(prev => { const n = new Set(prev); n.has(id) ? n.delete(id) : n.add(id); return n; });
  return (
    <aside className="cat-nav">
      <div className={`cat-row ${selected === '' ? 'active' : ''}`} onClick={() => onSelect('')}>
        <span className="cat-arrow" /><span className="cat-name">All commands</span><span className="cat-count">{data.total}</span>
      </div>
      {data.tree.map(n => <Node key={n.id} node={n} selected={selected} open={open} toggle={toggle} select={onSelect} depth={0} />)}
      {data.uncategorised > 0 && (
        <div className={`cat-row ${selected === '_none' ? 'active' : ''}`} onClick={() => onSelect('_none')}>
          <span className="cat-arrow" /><span className="cat-name muted">Uncategorised</span><span className="cat-count">{data.uncategorised}</span>
        </div>
      )}
    </aside>
  );
}
