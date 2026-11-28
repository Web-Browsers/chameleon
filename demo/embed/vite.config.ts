import { defineConfig, type Plugin } from 'vite';
import { createRequire } from 'node:module';
import path from 'node:path';
import fs from 'node:fs';
import { server as wisp, logging as wispLogging } from '@mercuryworkshop/wisp-js/server';

const require = createRequire(import.meta.url);
const libDist = path.join(path.dirname(require.resolve('chameleon.js/package.json')), 'dist');
const ENGINE = ['chameleon.wasm', 'chameleon.wasm.zst'];
const mime = (n: string) =>
  n.endsWith('.wasm') ? 'application/wasm' :
    n.endsWith('.js') ? 'text/javascript' : 'application/octet-stream';

function libxulEngine(): Plugin {
  return {
    name: 'libxul-engine',
    configureServer(server) {
      server.middlewares.use((req, res, next) => {
        const name = (req.url || '').split('?')[0].replace(/^\//, '');
        if (ENGINE.includes(name) && fs.existsSync(path.join(libDist, name))) {
          res.setHeader('Content-Type', mime(name));
          res.setHeader('Cache-Control', 'no-store');
          fs.createReadStream(path.join(libDist, name)).pipe(res);
          return;
        }
        next();
      });
    },
    generateBundle() {
      for (const name of ENGINE) {
        const p = path.join(libDist, name);
        if (fs.existsSync(p)) {
          this.emitFile({ type: 'asset', fileName: name, source: fs.readFileSync(p) });
        }
      }
    },
  };
}

function wispProxy(): Plugin {
  return {
    name: 'wisp-proxy',
    configureServer(server) {
      wisp.options.allow_loopback_ips = true;
      wisp.options.allow_private_ips = true;
      if (process.env.CHAMELEON_WISP_DEBUG) wispLogging.set_level(wispLogging.DEBUG);
      server.httpServer?.on('upgrade', (req, socket, head) => {
        if ((req.url || '').startsWith('/wisp')) {
          wisp.routeRequest(req, socket as any, head);
        }
      });
    },
  };
}

const coop = {
  'Cross-Origin-Opener-Policy': 'same-origin',
  'Cross-Origin-Embedder-Policy': 'require-corp',
};

const wasmCompressed = fs.existsSync(path.join(libDist, 'chameleon.wasm.zst'));
const CHAMELEON_WASM = { url: wasmCompressed ? '/chameleon.wasm.zst' : '/chameleon.wasm', compressed: wasmCompressed };

export default defineConfig({
  plugins: [libxulEngine(), wispProxy()],
  define: { __CHAMELEON_WASM__: JSON.stringify(CHAMELEON_WASM) },
  optimizeDeps: { exclude: ['chameleon.js'] },
  build: { target: 'esnext' },
  server: { headers: coop },
  preview: { headers: coop },
});
