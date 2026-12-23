import { defineConfig } from 'vite';
import react from '@vitejs/plugin-react';

// BASE_PATH=/xscript-docs  npm run build   -> site served from a sub-path (e.g. behind a WordPress domain)
const base = (process.env.BASE_PATH || '').replace(/\/+$/, '');

// In development the React app runs on :5173 and forwards /api calls to the Express server on :4000
export default defineConfig({
  base: base + '/',
  plugins: [react()],
  server: { port: 5173, proxy: { [`${base}/api`]: { target: 'http://localhost:4000', rewrite: p => p.slice(base.length) } } },
});
