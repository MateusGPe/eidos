import { defineConfig } from 'astro/config';
import starlight from '@astrojs/starlight';
import mermaid from 'astro-mermaid';
import remarkGithubBlockquoteAlert from 'remark-github-blockquote-alert';

export default defineConfig({
  site: 'https://MateusGPe.github.io',
  base: '/eidos',
  markdown: {
    remarkPlugins: [remarkGithubBlockquoteAlert],
  },
  integrations: [
    mermaid({
      autoTheme: true,
    }),
    starlight({
      title: 'eidos',
      logo: {
        src: './src/assets/eidos-logo.svg',
        alt: 'eidos',
      },
      favicon: '/favicon.svg',
      description:
        'Deterministic HTML Template Induction & Structured Extraction Engine in C++20, C11, Python, and WebAssembly.',
      social: {
        github: 'https://github.com/MateusGPe/eidos',
      },
      customCss: ['./src/styles/custom.css'],
      sidebar: [
        {
          label: 'Getting Started',
          items: [
            { label: 'Quickstart', slug: 'quickstart' },
            { label: 'Features', slug: 'features' },
          ],
        },
        {
          label: 'Reference',
          items: [
            { label: 'CLI Reference', slug: 'cli' },
            { label: 'Python Package (eidos-html)', slug: 'python' },
            { label: 'C & C++ API', slug: 'api' },
            { label: 'CSS Signatures', slug: 'css' },
            { label: 'RuntimeContext & Heuristics', slug: 'context' },
            { label: 'Toolkit & Language Packs', slug: 'packs' },
            { label: 'Python & WASM Bindings', slug: 'bindings' },
          ],
        },
        {
          label: 'Internals',
          items: [
            { label: 'Architecture & Algorithms', slug: 'architecture' },
            { label: 'Testing, Sanitizers & Fuzzing', slug: 'testing-and-sanitizers' },
          ],
        },
        {
          label: 'Interactive',
          items: [
            { label: 'WASM Playground', slug: 'playground' },
          ],
        },
      ],
    }),
  ],
});
