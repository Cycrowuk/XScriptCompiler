import React, { useState } from 'react';
import { NavLink, Route, Routes, useNavigate } from 'react-router-dom';
import { useApi, useDebounced } from './hooks.js';
import Home from './pages/Home.jsx';
import Functions from './pages/Functions.jsx';
import FunctionDetail from './pages/FunctionDetail.jsx';
import Constants from './pages/Constants.jsx';
import Reference from './pages/Reference.jsx';
import { Loading, ErrorBox } from './components.jsx';

function SearchBox() {
  const [q, setQ] = useState('');
  const dq = useDebounced(q);
  const nav = useNavigate();
  const { data } = useApi('search', { q: dq });
  const open = q.length >= 2 && data;
  const go = to => { setQ(''); nav(to); };
  return (
    <div className="search">
      <input value={q} onChange={e => setQ(e.target.value)} placeholder="Search commands, constants, properties…" />
      {open && (
        <div className="results">
          {data.functions.map(f => (
            <div key={f.id} className="result" onClick={() => go(`/functions/${f.id}`)}>
              <b>{f.name}</b> <span className="muted">{f.group}</span>
              <div className="muted small">{f.description}</div>
            </div>
          ))}
          {data.constants.map(c => (
            <div key={c.id} className="result" onClick={() => go(`/constants?q=${encodeURIComponent(c.name)}`)}>
              <code>{c.name}</code> <span className="muted">constant · {c.value}</span>
            </div>
          ))}
          {data.properties.map(p => (
            <div key={p.name} className="result" onClick={() => go(`/reference/properties?q=${encodeURIComponent(p.name)}`)}>
              <b>{p.name}</b> <span className="muted">property</span>
            </div>
          ))}
          {data.scripts.map(s => (
            <div key={s.name} className="result" onClick={() => go(`/reference/scripts?q=${encodeURIComponent(s.name)}`)}>
              <code>{s.name}</code> <span className="muted">script · {s.args} args</span>
            </div>
          ))}
          {!data.functions.length && !data.constants.length && !data.properties.length && !data.scripts.length && <div className="result muted">No matches</div>}
        </div>
      )}
    </div>
  );
}

export default function App() {
  const { data: meta, error, loading } = useApi('meta');
  return (
    <>
      <header>
        <NavLink to="/" className="brand"><img src={`${import.meta.env.BASE_URL}xs-64.png`} alt="" />XScript Reference</NavLink>
        <nav>
          <NavLink to="/functions">Commands</NavLink>
          <NavLink to="/constants">Constants</NavLink>
          <NavLink to="/reference">Reference</NavLink>
        </nav>
        <SearchBox />
      </header>
      <main>
        {loading && <Loading />}
        {error && <ErrorBox message={error} />}
        {meta && (
          <Routes>
            <Route path="/" element={<Home meta={meta} />} />
            <Route path="/functions" element={<Functions />} />
            <Route path="/functions/:id" element={<FunctionDetail />} />
            <Route path="/constants" element={<Constants />} />
            <Route path="/reference/:section?" element={<Reference />} />
            <Route path="*" element={<p>Page not found.</p>} />
          </Routes>
        )}
      </main>
    </>
  );
}
