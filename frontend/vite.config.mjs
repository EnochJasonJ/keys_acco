import { defineConfig } from 'vite';

const juceFrontend = process.env.KEYS_JUCE_FRONTEND;
if (!juceFrontend) throw new Error('KEYS_JUCE_FRONTEND must point to the JUCE 8 frontend module');

export default defineConfig({
  base: './',
  resolve: { alias: { '@juce-native': juceFrontend } },
  build: {
    target: 'safari16',
    minify: 'esbuild',
    modulePreload: false,
    rollupOptions: {
      output: { entryFileNames: 'keys.js', assetFileNames: 'keys[extname]' },
    },
  },
});
