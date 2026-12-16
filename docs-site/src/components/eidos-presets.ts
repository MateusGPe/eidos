export interface FitConfigOverrides {
  fitMode?: number; // 0=auto, 1=list, 2=page, 3=hybrid
  topKRegions?: number;
  similarityThreshold?: number;
  simhashMaxHamming?: number;
  minSlotEntropy?: number;
  ignoreHashedClasses?: boolean;
  keepAllAttrs?: boolean;
  deduplicateTextMirrorAttrs?: boolean;
  enableCssCanonicalization?: boolean;
  enableIterativeFullPage?: boolean;
  enableWrapperContraction?: boolean;
  enableDbscanClustering?: boolean;
  enableTokenLcs?: boolean;
  enablePartialTreeAlignment?: boolean;
  enableMinhashLsh?: boolean;
  enableWeightedStm?: boolean;
  enableLandmarkAnchoring?: boolean;
  enableContextPropagation?: boolean;
}

export interface DiagConfigOverrides {
  minRequiredFillRate?: number;
  minTypeConformance?: number;
  maxSimhashHamming?: number;
  minRecordCount?: number;
  maxCardinalityDropRatio?: number;
}

export interface ExtractOptionsOverrides {
  normalizeValues?: boolean;
  baseUrl?: string;
}

export interface LabeledSeedSpec {
  slotName: string;
  values: string[];
}

export interface PresetSpec {
  id: string;
  group: string;
  label: string;
  quickPill?: boolean;
  action: string;
  html: string;
  context: string;
  extraHtml?: string;
  css?: string;
  bindJson?: string;
  wantedSeeds?: string[];
  labeledSeeds?: LabeledSeedSpec[];
  fitConfig?: FitConfigOverrides;
  extractOptions?: ExtractOptionsOverrides;
  diagConfig?: DiagConfigOverrides;
  showPanels?: {
    config?: boolean;
    extraHtml?: boolean;
    css?: boolean;
    bind?: boolean;
  };
}

export const DOC_SEPARATOR = '<!-- EIDOS_DOC_SEPARATOR -->';

export const DEFAULT_CONTEXT = `{
  "ignore_hashed_classes": true,
  "min_slot_entropy": 0.0
}`;

export const ECOMMERCE_HTML = `<section class="catalog-grid">
  <article class="product-card _css_9a2f">
    <h3 class="title">Mechanical Keyboard Pro</h3>
    <span class="price">$149.99</span>
    <span class="badge">In Stock</span>
    <a class="link" href="/products/mk-pro">Details</a>
  </article>
  <article class="product-card _css_4b1c">
    <h3 class="title">USB-C Multiport Hub</h3>
    <span class="price">$49.00</span>
    <span class="badge">In Stock</span>
    <a class="link" href="/products/usbc-hub">Details</a>
  </article>
  <article class="product-card _css_8e3d">
    <h3 class="title">4K Ultrawide Monitor</h3>
    <span class="price">$599.00</span>
    <span class="badge">Low Stock</span>
    <a class="link" href="/products/4k-monitor">Details</a>
  </article>
</section>`;

const NEWS_HTML = `<main class="feed">
  <div class="story">
    <a class="headline" href="/post/eidos-v01">Eidos Induces Schemas Without LLMs</a>
    <time datetime="2026-12-10">2026-12-10</time>
    <span class="author">Systems Team</span>
  </div>
  <div class="story">
    <a class="headline" href="/post/flatdom-arena">Inside the FlatDOM Arena</a>
    <time datetime="2026-12-12">2026-12-12</time>
    <span class="author">Core Engineering</span>
  </div>
  <div class="story">
    <a class="headline" href="/post/stm-alignment">Simple Tree Matching at Scale</a>
    <time datetime="2026-12-15">2026-12-15</time>
    <span class="author">Research Group</span>
  </div>
</main>`;

const FULLPAGE_HTML = `<!doctype html>
<html lang="en">
<head>
  <title>Eidos Electronics Store - Keyboards</title>
  <meta name="description" content="Deterministic catalog page" />
  <meta property="og:site_name" content="Eidos Store" />
</head>
<body>
  <header class="site-header">
    <h1>Mechanical Keyboards</h1>
  </header>
  <main>
    <ul class="product-list">
      <li class="item">
        <span class="name">Tactile 75%</span>
        <span class="price">$129.00</span>
      </li>
      <li class="item">
        <span class="name">Linear 65%</span>
        <span class="price">$109.00</span>
      </li>
      <li class="item">
        <span class="name">Split Ergonomic</span>
        <span class="price">$249.00</span>
      </li>
    </ul>
  </main>
  <footer>Copyright 2026 Eidos Store</footer>
</body>
</html>`;

const PAGE_MODE_DOC1 = `<main class="detail-page">
  <h1 class="sku-title">Pro Studio Headphones</h1>
  <div class="meta">
    <span class="brand">AcousticLab</span>
    <span class="sku">AL-900</span>
    <span class="price">$299.00</span>
  </div>
  <p class="summary">Open-back reference headphones for studio mastering.</p>
</main>`;

const PAGE_MODE_EXTRA_DOCS = `<main class="detail-page">
  <h1 class="sku-title">Condenser USB Mic</h1>
  <div class="meta">
    <span class="brand">VoiceCraft</span>
    <span class="sku">VC-220</span>
    <span class="price">$139.50</span>
  </div>
  <p class="summary">Cardioid studio microphone with zero-latency monitoring.</p>
</main>
${DOC_SEPARATOR}
<main class="detail-page">
  <h1 class="sku-title">Desktop DAC Amp</h1>
  <div class="meta">
    <span class="brand">AcousticLab</span>
    <span class="sku">AL-DAC1</span>
    <span class="price">$189.00</span>
  </div>
  <p class="summary">Balanced 32-bit USB-C digital-to-analog converter.</p>
</main>`;

const HYBRID_HTML = `<div class="page-shell">
  <nav class="breadcrumbs">
    <a class="crumb" href="/">Home</a>
    <a class="crumb" href="/audio">Audio</a>
    <a class="crumb" href="/audio/monitors">Studio Monitors</a>
  </nav>
  <section class="catalog-grid">
    <article class="card">
      <h2 class="model">Nearfield 5"</h2>
      <span class="price">$199.00</span>
    </article>
    <article class="card">
      <h2 class="model">Nearfield 8"</h2>
      <span class="price">$349.00</span>
    </article>
    <article class="card">
      <h2 class="model">Subwoofer 10"</h2>
      <span class="price">$429.00</span>
    </article>
  </section>
</div>`;

const SEEDS_HTML = `<section class="catalog">
  <div class="row">
    <span class="col-a">KVM Switch 4K</span>
    <span class="col-b">$89.00</span>
    <span class="col-c">4.8</span>
  </div>
  <div class="row">
    <span class="col-a">Thunderbolt Dock</span>
    <span class="col-b">$219.00</span>
    <span class="col-c">4.9</span>
  </div>
  <div class="row">
    <span class="col-a">NVMe Enclosure</span>
    <span class="col-b">$39.50</span>
    <span class="col-c">4.6</span>
  </div>
</section>`;

const NORMALIZE_HTML = `<section class="listings">
  <article class="listing">
    <a class="title" href="/deals/ergo-chair">Ergonomic Mesh Chair</a>
    <span class="price">$349.95</span>
    <span class="discount">15%</span>
    <time datetime="2026-12-01">2026-12-01</time>
    <span class="in-stock">true</span>
    <a class="spec" href="../specs/chair.pdf">Spec Sheet</a>
  </article>
  <article class="listing">
    <a class="title" href="/deals/standing-desk">Dual-Motor Standing Desk</a>
    <span class="price">$599.00</span>
    <span class="discount">20%</span>
    <time datetime="2026-12-05">2026-12-05</time>
    <span class="in-stock">false</span>
    <a class="spec" href="../specs/desk.pdf">Spec Sheet</a>
  </article>
</section>`;

const CSS_CANON_HTML = `<section class="list">
  <div class="sc-x9f1a2">
    <span class="sc-k2b8c1">Graphite Laptop Stand</span>
    <span class="sc-m7d4e2">$54.00</span>
  </div>
  <div class="sc-q3p9z4">
    <span class="sc-r8w1v3">Aluminum Cable Tray</span>
    <span class="sc-t5n2y6">$29.00</span>
  </div>
  <div class="sc-h4j6u8">
    <span class="sc-c1l7s5">Desk Mat Felt XL</span>
    <span class="sc-p9a3f7">$35.00</span>
  </div>
</section>`;

const CSS_CANON_STYLES = `.sc-x9f1a2, .sc-q3p9z4, .sc-h4j6u8 {
  display: flex;
  flex-direction: column;
  padding: 12px;
  border: 1px solid #e2e8f0;
  border-radius: 8px;
}
.sc-k2b8c1, .sc-r8w1v3, .sc-c1l7s5 {
  font-size: 16px;
  font-weight: 600;
  color: #0f172a;
}
.sc-m7d4e2, .sc-t5n2y6, .sc-p9a3f7 {
  font-size: 14px;
  font-weight: 700;
  color: #059669;
}`;

const I18N_HTML = `<section class="vitrine">
  <article class="produto">
    <h3 class="nome">Cafeteira Espresso</h3>
    <span class="preco">R$ 1.299,90</span>
    <span class="avaliacao">4,8 estrelas</span>
    <span class="codigo">SKU-1042</span>
  </article>
  <article class="produto">
    <h3 class="nome">Moedor Cônico Inox</h3>
    <span class="preco">R$ 489,50</span>
    <span class="avaliacao">4,9 estrelas</span>
    <span class="codigo">SKU-2088</span>
  </article>
  <article class="produto">
    <h3 class="nome">Chaleira Bico de Ganso</h3>
    <span class="preco">R$ 279,00</span>
    <span class="avaliacao">4,7 estrelas</span>
    <span class="codigo">SKU-3115</span>
  </article>
</section>`;

const I18N_CONTEXT = `{
  "languages": ["pt", "en", "currency_global"],
  "locale": "pt-BR",
  "non_price_number_exclusions": ["estrelas", "avaliacao"],
  "type_pattern_regexes": {
    "UUID": ["^SKU-[0-9]{4}$"]
  }
}`;

const NOISE_HTML = `<ul class="results">
  <li class="result-item is-active logged-in" data-gtm-id="click-1" data-track="pos-1">
    <a class="title" href="/doc/1" data-ga-event="outbound">Deterministic Parsing</a>
    <span class="tag">Core</span>
  </li>
  <li class="result-item" data-gtm-id="click-2" data-track="pos-2">
    <a class="title" href="/doc/2" data-ga-event="outbound">SimHash Clustering</a>
    <span class="tag">Algorithm</span>
  </li>
  <li class="result-item js-hydrated" data-gtm-id="click-3" data-track="pos-3">
    <a class="title" href="/doc/3" data-ga-event="outbound">Exam Gates</a>
    <span class="tag">Reliability</span>
  </li>
</ul>`;

const NOISE_CONTEXT = `{
  "ignore_hashed_classes": true,
  "transient_state_classes": ["logged-in", "active"],
  "transient_state_class_prefixes": ["is-", "js-"],
  "analytics_attr_prefixes": ["data-gtm", "data-track", "data-ga"]
}`;

const DIAG_DRIFT_TEST_HTML = `<section class="catalog-grid">
  <article class="product-card">
    <h3 class="title">Mechanical Keyboard Pro</h3>
    <span class="price">$149.99</span>
    <span class="badge">In Stock</span>
  </article>
</section>`;

const BIND_SLOTS_JSON = `{
  "rename": {
    "title": "product_name",
    "price": "sale_price",
    "link_href": "product_url"
  },
  "required": ["product_name", "sale_price"],
  "optional": ["badge"]
}`;

export const PRESETS: PresetSpec[] = [
  // 1. Core Extraction
  {
    id: 'ecommerce',
    group: 'Core Extraction',
    label: 'E-Commerce Cards',
    quickPill: true,
    action: 'extract',
    html: ECOMMERCE_HTML,
    context: DEFAULT_CONTEXT,
  },
  {
    id: 'news',
    group: 'Core Extraction',
    label: 'News Feed',
    quickPill: true,
    action: 'extract',
    html: NEWS_HTML,
    context: DEFAULT_CONTEXT,
  },
  {
    id: 'fullpage',
    group: 'Core Extraction',
    label: 'Iterative Full-Page',
    action: 'jinja2',
    html: FULLPAGE_HTML,
    context: DEFAULT_CONTEXT,
    fitConfig: {
      enableIterativeFullPage: true,
    },
    showPanels: { config: true },
  },

  // 2. Modes & Seeds
  {
    id: 'page-mode',
    group: 'Modes & Multi-Doc',
    label: 'Page Mode (Multi-Doc)',
    quickPill: true,
    action: 'extract',
    html: PAGE_MODE_DOC1,
    extraHtml: PAGE_MODE_EXTRA_DOCS,
    context: DEFAULT_CONTEXT,
    fitConfig: {
      fitMode: 2, // EIDOS_FIT_MODE_PAGE
      minSlotEntropy: 0.0,
    },
    showPanels: { config: true, extraHtml: true },
  },
  {
    id: 'hybrid-topk',
    group: 'Modes & Multi-Doc',
    label: 'Hybrid + Top-K Regions',
    action: 'extract',
    html: HYBRID_HTML,
    context: DEFAULT_CONTEXT,
    fitConfig: {
      fitMode: 3, // EIDOS_FIT_MODE_HYBRID
      topKRegions: 2,
      minSlotEntropy: 0.0,
    },
    showPanels: { config: true },
  },
  {
    id: 'seeds',
    group: 'Modes & Multi-Doc',
    label: 'Wanted & Labeled Seeds',
    action: 'extract',
    html: SEEDS_HTML,
    context: DEFAULT_CONTEXT,
    wantedSeeds: ['KVM Switch 4K', '$89.00'],
    labeledSeeds: [
      { slotName: 'product_name', values: ['KVM Switch 4K', 'Thunderbolt Dock'] },
      { slotName: 'unit_price', values: ['$89.00', '$219.00'] },
      { slotName: 'rating', values: ['4.8', '4.9'] },
    ],
    showPanels: { config: true },
  },

  // 3. Normalization & Schemas
  {
    id: 'normalize',
    group: 'Normalization & Schemas',
    label: 'Typed Normalize + Base URL',
    quickPill: true,
    action: 'extract',
    html: NORMALIZE_HTML,
    context: DEFAULT_CONTEXT,
    extractOptions: {
      normalizeValues: true,
      baseUrl: 'https://shop.eidos.dev/catalog/deals',
    },
    showPanels: { config: true },
  },
  {
    id: 'schema-json',
    group: 'Normalization & Schemas',
    label: 'Export JSON Schema',
    action: 'schema-json',
    html: ECOMMERCE_HTML,
    context: DEFAULT_CONTEXT,
  },
  {
    id: 'schema-pydantic',
    group: 'Normalization & Schemas',
    label: 'Export Pydantic v2',
    action: 'schema-pydantic',
    html: ECOMMERCE_HTML,
    context: DEFAULT_CONTEXT,
  },
  {
    id: 'schema-ts',
    group: 'Normalization & Schemas',
    label: 'Export TypeScript',
    quickPill: true,
    action: 'schema-ts',
    html: ECOMMERCE_HTML,
    context: DEFAULT_CONTEXT,
  },

  // 4. CSS, Context & Packs
  {
    id: 'css-canon',
    group: 'CSS, Context & Packs',
    label: 'CSS Canonicalization',
    quickPill: true,
    action: 'extract',
    html: CSS_CANON_HTML,
    css: CSS_CANON_STYLES,
    context: DEFAULT_CONTEXT,
    fitConfig: {
      enableCssCanonicalization: true,
      ignoreHashedClasses: false,
    },
    showPanels: { config: true, css: true },
  },
  {
    id: 'i18n-packs',
    group: 'CSS, Context & Packs',
    label: 'i18n Locale & Custom Regex',
    action: 'extract',
    html: I18N_HTML,
    context: I18N_CONTEXT,
    extractOptions: {
      normalizeValues: true,
      baseUrl: '',
    },
    showPanels: { config: true },
  },
  {
    id: 'noise-filters',
    group: 'CSS, Context & Packs',
    label: 'Analytics & State Filters',
    action: 'rules',
    html: NOISE_HTML,
    context: NOISE_CONTEXT,
    fitConfig: {
      keepAllAttrs: false,
      deduplicateTextMirrorAttrs: true,
    },
    showPanels: { config: true },
  },

  // 5. Diagnostics, Binding & Distillation
  {
    id: 'diagnostics',
    group: 'Diagnostics, Binding & Distill',
    label: 'Exam Gates (Diag)',
    quickPill: true,
    action: 'diagnostics',
    html: ECOMMERCE_HTML,
    extraHtml: DIAG_DRIFT_TEST_HTML,
    context: DEFAULT_CONTEXT,
    diagConfig: {
      minRequiredFillRate: 0.9,
      minTypeConformance: 0.8,
      minRecordCount: 2,
      maxCardinalityDropRatio: 0.5,
    },
    showPanels: { config: true, extraHtml: true },
  },
  {
    id: 'bind-slots',
    group: 'Diagnostics, Binding & Distill',
    label: 'Slot Binding (bindSlots)',
    action: 'extract',
    html: ECOMMERCE_HTML,
    context: DEFAULT_CONTEXT,
    bindJson: BIND_SLOTS_JSON,
    showPanels: { bind: true },
  },
  {
    id: 'distill',
    group: 'Diagnostics, Binding & Distill',
    label: 'DOM Distill',
    quickPill: true,
    action: 'distill-json',
    html: ECOMMERCE_HTML,
    context: DEFAULT_CONTEXT,
  },
  {
    id: 'jinja2',
    group: 'Diagnostics, Binding & Distill',
    label: 'Emit Jinja2',
    action: 'jinja2',
    html: ECOMMERCE_HTML,
    context: DEFAULT_CONTEXT,
  },
  {
    id: 'xsel2',
    group: 'Diagnostics, Binding & Distill',
    label: 'Export xsel2',
    action: 'xsel2',
    html: ECOMMERCE_HTML,
    context: DEFAULT_CONTEXT,
  },
];

export const PRESET_MAP: Record<string, PresetSpec> = Object.fromEntries(
  PRESETS.map((p) => [p.id, p])
);

export function getPresetGroups(): Array<{ group: string; items: PresetSpec[] }> {
  const groups: Array<{ group: string; items: PresetSpec[] }> = [];
  const byName = new Map<string, PresetSpec[]>();
  for (const p of PRESETS) {
    let list = byName.get(p.group);
    if (!list) {
      list = [];
      byName.set(p.group, list);
      groups.push({ group: p.group, items: list });
    }
    list.push(p);
  }
  return groups;
}
