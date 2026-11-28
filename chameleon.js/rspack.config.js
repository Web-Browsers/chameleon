import path from 'node:path';
import { fileURLToPath } from 'node:url';
import rspack from '@rspack/core';

const here = path.dirname(fileURLToPath(import.meta.url));
const wasm = (f) => path.resolve(here, 'wasm', f);

export default {
  target: 'web',
  mode: 'production',
  entry: './js/index.ts',
  experiments: { outputModule: true },
  output: {
    path: path.resolve(here, 'dist'),
    filename: 'chameleon.js',
    library: { type: 'module' },
    module: true,
    clean: false,
  },
  resolve: { extensions: ['.ts', '.js', '.mjs'] },
  module: {
    rules: [
      {
        test: /\.ts$/,
        use: {
          loader: 'builtin:swc-loader',
          options: { jsc: { parser: { syntax: 'typescript' }, target: 'es2022' } },
        },
      },
      { resourceQuery: /source/, type: 'asset/source' },
      { resourceQuery: /inline/, type: 'asset/inline', generator: { dataUrl: { mimetype: 'application/octet-stream', encoding: 'base64' } } },
    ],
  },
  plugins: [
    new rspack.CopyRspackPlugin({
      patterns: [
        ...(process.env.CHAMELEON_RELEASE === '1'
          ? [{ from: wasm('chameleon.wasm.zst'), to: 'chameleon.wasm.zst', noErrorOnMissing: true }]
          : [{ from: wasm('chameleon.wasm'), to: 'chameleon.wasm', noErrorOnMissing: true }]),
      ],
    }),
  ],
  optimization: { minimize: false },
};
