import { Compartment, EditorState } from '@codemirror/state';
import { EditorView, keymap } from '@codemirror/view';
import { basicSetup } from 'codemirror';
import { html } from '@codemirror/lang-html';
import { json } from '@codemirror/lang-json';
import { oneDark } from '@codemirror/theme-one-dark';

const lightTheme = EditorView.theme(
  {
    '&': {
      backgroundColor: '#ffffff',
      color: '#1e293b',
    },
    '.cm-content': {
      caretColor: '#0891b2',
    },
    '.cm-gutters': {
      backgroundColor: '#f8fafc',
      color: '#64748b',
      borderRight: '1px solid #e2e8f0',
    },
    '.cm-activeLine': {
      backgroundColor: '#f1f5f9',
    },
    '.cm-activeLineGutter': {
      backgroundColor: '#e2e8f0',
    },
  },
  { dark: false }
);

const sharedLayoutTheme = EditorView.theme({
  '&': {
    height: '100%',
    fontSize: '12.5px',
    fontFamily: "var(--sl-font-mono, ui-monospace, SFMono-Regular, Menlo, monospace)",
  },
  '.cm-scroller': {
    overflow: 'auto',
    fontFamily: 'inherit',
    lineHeight: '1.5',
  },
  '.cm-gutters': {
    minWidth: '2.4rem',
  },
  '.cm-lineNumbers .cm-gutterElement': {
    padding: '0 8px 0 6px',
  },
});

function isDarkTheme(): boolean {
  return document.documentElement.dataset.theme !== 'light';
}

export interface EidosPlaygroundEditors {
  getHtml: () => string;
  setHtml: (v: string) => void;
  getContext: () => string;
  setContext: (v: string) => void;
  setOutput: (v: string, mode?: 'json' | 'html' | 'text', isError?: boolean) => void;
}

export function createEidosPlaygroundEditors(
  htmlHost: HTMLElement,
  ctxHost: HTMLElement,
  outHost: HTMLElement,
  onRun: () => void
): EidosPlaygroundEditors {
  const themeCompartment = new Compartment();
  const outLangCompartment = new Compartment();

  const currentThemeExt = () => (isDarkTheme() ? oneDark : lightTheme);

  const runKeymap = keymap.of([
    {
      key: 'Mod-Enter',
      run: () => {
        onRun();
        return true;
      },
    },
  ]);

  const htmlView = new EditorView({
    parent: htmlHost,
    state: EditorState.create({
      doc: '',
      extensions: [
        basicSetup,
        html(),
        runKeymap,
        sharedLayoutTheme,
        themeCompartment.of(currentThemeExt()),
      ],
    }),
  });

  const ctxView = new EditorView({
    parent: ctxHost,
    state: EditorState.create({
      doc: '{}',
      extensions: [
        basicSetup,
        json(),
        runKeymap,
        sharedLayoutTheme,
        themeCompartment.of(currentThemeExt()),
      ],
    }),
  });

  const outView = new EditorView({
    parent: outHost,
    state: EditorState.create({
      doc: 'Loading eidos_wasm.wasm...',
      extensions: [
        basicSetup,
        outLangCompartment.of(json()),
        EditorState.readOnly.of(true),
        EditorView.editable.of(false),
        sharedLayoutTheme,
        themeCompartment.of(currentThemeExt()),
      ],
    }),
  });

  const observer = new MutationObserver(() => {
    const ext = currentThemeExt();
    for (const view of [htmlView, ctxView, outView]) {
      view.dispatch({ effects: themeCompartment.reconfigure(ext) });
    }
  });
  observer.observe(document.documentElement, {
    attributes: true,
    attributeFilter: ['data-theme'],
  });

  const replaceDoc = (view: EditorView, value: string) => {
    view.dispatch({
      changes: { from: 0, to: view.state.doc.length, insert: value },
    });
  };

  return {
    getHtml: () => htmlView.state.doc.toString(),
    setHtml: (v: string) => replaceDoc(htmlView, v),
    getContext: () => ctxView.state.doc.toString(),
    setContext: (v: string) => replaceDoc(ctxView, v),
    setOutput: (v: string, mode: 'json' | 'html' | 'text' = 'json', isError = false) => {
      outHost.dataset.error = isError ? 'true' : 'false';
      const langExt = isError || mode === 'text' ? [] : mode === 'html' ? html() : json();
      outView.dispatch({
        effects: outLangCompartment.reconfigure(langExt),
        changes: { from: 0, to: outView.state.doc.length, insert: v },
      });
    },
  };
}
