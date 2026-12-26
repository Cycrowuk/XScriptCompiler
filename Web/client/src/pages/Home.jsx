import React from 'react';
import { Link } from 'react-router-dom';

export default function Home({ meta }) {
  const c = meta.counts;
  const tiles = [
    ['Commands', c.functions, '/functions'],
    ['Constants', c.constants, '/constants'],
    ['Properties', c.properties, '/reference/properties'],
    ['Scripts', c.scripts, '/reference/scripts'],
    ['Data types', c.datatypes, '/reference/datatypes'],
    ['Wares', c.wares, '/reference/wares'],
  ];
  return (
    <>
      <div className="hero">
        <img src={`${import.meta.env.BASE_URL}xs-128.png`} alt="XScript" />
        <h1>{meta.game.name || 'XScript'} reference</h1>
        <div className="pill">engine {meta.game.engineMin}–{meta.game.engineMax}</div>
        <p>Generated from <code>{meta.file}</code> · updated {new Date(meta.modified).toLocaleString()}</p>
      </div>
      <div className="tiles">
        {tiles.map(([label, n, to]) => (
          <Link key={label} to={to} className="tile"><div className="num">{n.toLocaleString()}</div>{label}</Link>
        ))}
      </div>
      <p>Use the search box above to find a command, constant or property, or browse by category.</p>
    </>
  );
}
