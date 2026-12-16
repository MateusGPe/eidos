#!/usr/bin/env node
import assert from 'node:assert/strict';
import fs from 'node:fs';
import { createRequire } from 'node:module';
import path from 'node:path';
import { fileURLToPath } from 'node:url';
import vm from 'node:vm';
import { DOC_SEPARATOR, PRESETS } from '../docs-site/src/components/eidos-presets.ts';

const __dirname = path.dirname(fileURLToPath(import.meta.url));
const ROOT_DIR = path.resolve(__dirname, '..');
const WASM_JS = path.join(ROOT_DIR, 'docs-site', 'public', 'wasm', 'eidos_wasm.js');

function loadWasmFactory(wasmJsPath) {
  const code = fs.readFileSync(wasmJsPath, 'utf8');
  const modObj = { exports: {} };
  const sandbox = {
    module: modObj,
    exports: modObj.exports,
    require: createRequire(wasmJsPath),
    __dirname: path.dirname(wasmJsPath),
    __filename: wasmJsPath,
    process,
    console,
    Buffer,
    TextDecoder,
    TextEncoder,
    URL,
    WebAssembly,
    setTimeout,
    clearTimeout,
    performance,
  };
  sandbox.globalThis = sandbox;
  vm.runInNewContext(code, sandbox, { filename: wasmJsPath });
  return typeof modObj.exports === 'function' ? modObj.exports : sandbox.createEidosModule;
}

const createEidosModule = loadWasmFactory(WASM_JS);
const mod = await createEidosModule({
  locateFile: (file) => path.join(path.dirname(WASM_JS), file),
});

function runPreset(p) {
  let ctx = null;
  let docs = null;
  let cssList = null;
  let wantedList = null;
  let labeledList = null;
  let model = null;
  let boundModel = null;

  try {
    ctx = new mod.EidosContext();
    const ctxText = (p.context || '').trim();
    if (ctxText && ctxText !== '{}') {
      assert.equal(ctx.loadJson(ctxText, true), true, `${p.id}: invalid RuntimeContext JSON`);
    }

    cssList = new mod.StringList();
    const cssText = (p.css || '').trim();
    if (cssText) cssList.push_back(cssText);

    const fc = p.fitConfig || {};
    const eo = p.extractOptions || {};
    const dcDistill = p.distillConfig || {};

    if (p.action === 'distill-json' || p.action === 'distill-html') {
      const fmt = p.action === 'distill-json' ? 'json' : 'html';
      const out =
        cssText || dcDistill.enableCetdBoilerplateRemoval
          ? mod.distillHtmlConfigured(
              p.html,
              fmt,
              cssList,
              Boolean(fc.enableCssCanonicalization),
              Boolean(dcDistill.enableCetdBoilerplateRemoval),
              ctx
            )
          : mod.distillHtmlWithContext(p.html, fmt, ctx);
      return out;
    }

    docs = new mod.StringList();
    docs.push_back(p.html);
    const extraText = (p.extraHtml || '').trim();
    const isMultiDocFit = fc.fitMode === 2 && extraText.length > 0;
    if (isMultiDocFit) {
      for (const part of extraText.split(DOC_SEPARATOR)) {
        const trimmed = part.trim();
        if (trimmed) docs.push_back(trimmed);
      }
    }

    wantedList = new mod.StringList();
    for (const s of p.wantedSeeds || []) {
      const t = s.trim();
      if (t) wantedList.push_back(t);
    }

    labeledList = new mod.LabeledSeedList();
    for (const entry of p.labeledSeeds || []) {
      const vals = new mod.StringList();
      for (const v of entry.values) vals.push_back(String(v));
      labeledList.push_back({ slotName: String(entry.slotName), values: vals });
      vals.delete();
    }

    const fitCfg = Object.assign(mod.defaultFitConfig(), {
      ...fc,
      enableCssCanonicalization: Boolean(fc.enableCssCanonicalization || cssText.length > 0),
    });

    model = mod.fitHtmlBatchConfigured(docs, cssList, fitCfg, wantedList, labeledList, ctx);
    let activeModel = model;
    if (p.bindJson && p.bindJson.trim()) {
      boundModel = model.bindSlots(p.bindJson);
      activeModel = boundModel;
    }

    const targetHtml = !isMultiDocFit && extraText.length > 0 ? extraText : p.html;
    const normalizeValues = Boolean(eo.normalizeValues);
    const baseUrl = eo.baseUrl || '';
    const extBipartite = Boolean(eo.enableBipartiteSlotMatching);

    switch (p.action) {
      case 'extract':
        return activeModel.extractHtmlConfigured(targetHtml, cssList, normalizeValues, baseUrl, extBipartite);
      case 'diagnostics': {
        const diagCfg = Object.assign(mod.defaultDiagConfig(), p.diagConfig || {});
        return activeModel.extractHtmlWithDiagConfigured(
          targetHtml,
          cssList,
          normalizeValues,
          baseUrl,
          extBipartite,
          diagCfg
        );
      }
      case 'rules':
        return activeModel.saveRulesJson();
      case 'schema-json':
        return activeModel.exportSchema(0);
      case 'schema-pydantic':
        return activeModel.exportSchema(1);
      case 'schema-ts':
        return activeModel.exportSchema(2);
      case 'jinja2':
        return activeModel.emitTemplate(0);
      case 'mustache':
        return activeModel.emitTemplate(1);
      case 'xsel2':
        return activeModel.exportXsel2Spec();
      default:
        throw new Error(`Unsupported action ${p.action} in preset ${p.id}`);
    }
  } finally {
    boundModel?.delete?.();
    model?.delete?.();
    labeledList?.delete?.();
    wantedList?.delete?.();
    cssList?.delete?.();
    docs?.delete?.();
    ctx?.delete?.();
  }
}

const FEATURE_CHECKS = {
  'apted-alignment': (out) => {
    const data = JSON.parse(out);
    assert.equal(data.records.length, 4, 'apted-alignment should extract 4 records');
    for (const rec of data.records) {
      const vals = Object.values(rec).map(String);
      assert.ok(vals.some((v) => v.includes('Item ')), 'missing title slot');
      assert.ok(vals.some((v) => v.includes('$')), 'missing price slot across promo-wrap');
    }
  },
  'unordered-siblings': (out) => {
    const data = JSON.parse(out);
    assert.equal(data.records.length, 4, 'unordered-siblings should extract 4 records');
    for (const rec of data.records) {
      assert.equal(Object.keys(rec).length, 3, 'all 4 records should share 3 unified slots');
    }
  },
  'disjunctive-schemas': (out) => {
    const data = JSON.parse(out);
    assert.equal(data.records.length, 4, 'disjunctive-schemas should extract all 4 mixed cards');
  },
  'sais-hdbscan': (out) => {
    const data = JSON.parse(out);
    assert.equal(data.records.length, 4, 'sais-hdbscan should extract 4 records');
  },
  'exalg-trinity': (out) => {
    const data = JSON.parse(out);
    assert.equal(data.records.length, 1, 'exalg-trinity should extract 1 page record');
    const vals = Object.values(data.records[0]).map(String);
    assert.ok(vals.includes('Widget Pro'), 'missing product name');
    assert.ok(vals.includes('$99.00'), 'missing product price');
    assert.ok(vals.includes('SKU-1001'), 'missing product SKU');
  },
  'robust-locators': (out) => {
    const data = JSON.parse(out);
    assert.equal(data.records.length, 2, 'robust-locators should recover 2 records on drifted DOM');
    const vals = data.records.flatMap((r) => Object.values(r).map(String));
    assert.ok(vals.includes('Delta') && vals.includes('Epsilon'), 'missing drifted records');
  },
  'bipartite-matching': (out) => {
    const data = JSON.parse(out);
    assert.equal(data.records.length, 2, 'bipartite-matching should recover 2 mutated records');
    for (const rec of data.records) {
      assert.equal(Object.keys(rec).length, 3, 'bipartite-matching should recover all 3 slots');
    }
  },
  'cetd-distill': (out) => {
    assert.ok(
      out.includes('Researchers demonstrated a linear-time structural parser'),
      'cetd-distill should preserve article prose'
    );
    assert.ok(!out.includes('top-nav'), 'cetd-distill should prune top-nav');
    assert.ok(!out.includes('footer-links'), 'cetd-distill should prune footer-links');
  },
  'css-modules-collision': (out) => {
    const data = JSON.parse(out);
    assert.equal(data.records.length, 2, 'css-modules-collision should extract 2 v2 job cards');
    const vals = data.records.flatMap((r) => Object.values(r).map(String));
    assert.ok(vals.includes('Distributed Systems Lead'), 'missing v2 job title');
    assert.ok(!vals.includes('Hire engineers fast'), 'sidebar promo should not collide with job cards');
  },
};

let passed = 0;
for (const p of PRESETS) {
  const out = runPreset(p);
  assert.ok(typeof out === 'string' && out.trim().length > 0, `${p.id}: empty output`);

  if (['extract', 'diagnostics', 'rules', 'schema-json', 'distill-json'].includes(p.action)) {
    const parsed = JSON.parse(out);
    if (p.action === 'extract' || p.action === 'diagnostics') {
      assert.ok(Array.isArray(parsed.records), `${p.id}: missing records array`);
    }
  } else if (p.action === 'schema-pydantic') {
    assert.ok(out.includes('BaseModel'), `${p.id}: expected Pydantic BaseModel`);
  } else if (p.action === 'schema-ts') {
    assert.ok(out.includes('interface '), `${p.id}: expected TypeScript interface`);
  } else if (p.action === 'jinja2') {
    assert.ok(out.includes('{%'), `${p.id}: expected Jinja2 syntax`);
  } else if (p.action === 'mustache') {
    assert.ok(out.includes('{{'), `${p.id}: expected Mustache syntax`);
  } else if (p.action === 'xsel2') {
    assert.ok(out.includes('version') || out.includes('records'), `${p.id}: expected xsel2 spec`);
  }

  if (FEATURE_CHECKS[p.id]) {
    FEATURE_CHECKS[p.id](out);
  }
  passed += 1;
  console.log(`PASS [${p.id}] (${p.action})`);
}

console.log(`\nAll ${passed}/${PRESETS.length} playground presets verified against eidos_wasm.`);
