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
  enableAptedAlignment?: boolean;
  aptedMaxNodes?: number;
  enableDisjunctiveSchemas?: boolean;
  enableUnorderedSiblingAlignment?: boolean;
  enableRobustLocators?: boolean;
  enableBipartiteSlotMatching?: boolean;
  enableSaisSuffixArray?: boolean;
  enableHdbscanClustering?: boolean;
  enableMultipageExalgTrinity?: boolean;
  enableCetdBoilerplateRemoval?: boolean;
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
  enableBipartiteSlotMatching?: boolean;
}

export interface DistillConfigOverrides {
  enableCetdBoilerplateRemoval?: boolean;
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
  distillConfig?: DistillConfigOverrides;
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
  {
    id: 'apted-alignment',
    group: 'Alignment & Clustering',
    label: 'AP-TED Cross-Depth Alignment',
    action: 'extract',
    html: `<div class="catalog">
  <div class="item">
    <h2 class="title">Item Alpha</h2>
    <span class="price">$19.99</span>
  </div>
  <div class="item">
    <h2 class="title">Item Beta</h2>
    <div class="promo-wrap" data-promo="1"><span class="price">$29.99</span></div>
  </div>
  <div class="item">
    <h2 class="title">Item Gamma</h2>
    <span class="price">$39.99</span>
  </div>
  <div class="item">
    <h2 class="title">Item Delta</h2>
    <div class="promo-wrap" data-promo="2"><span class="price">$49.99</span></div>
  </div>
</div>`,
    context: DEFAULT_CONTEXT,
    fitConfig: { enableAptedAlignment: true, aptedMaxNodes: 512 },
    showPanels: { config: true },
  },
  {
    id: 'unordered-siblings',
    group: 'Alignment & Clustering',
    label: 'Unordered Siblings (Hungarian)',
    action: 'extract',
    html: `<div class="cards">
  <div class="card">
    <h3 class="title">Alpha</h3>
    <span class="badge">NEW</span>
    <span class="price">$10</span>
  </div>
  <div class="card">
    <h3 class="title">Beta</h3>
    <span class="price">$20</span>
    <span class="badge">SALE</span>
  </div>
  <div class="card">
    <h3 class="title">Gamma</h3>
    <span class="badge">HOT</span>
    <span class="price">$30</span>
  </div>
  <div class="card">
    <h3 class="title">Delta</h3>
    <span class="price">$40</span>
    <span class="badge">TOP</span>
  </div>
</div>`,
    context: DEFAULT_CONTEXT,
    fitConfig: { enableUnorderedSiblingAlignment: true },
    showPanels: { config: true },
  },
  {
    id: 'disjunctive-schemas',
    group: 'Alignment & Clustering',
    label: 'Disjunctive Schemas (FiVaTech)',
    action: 'extract',
    html: `<div class="feed">
  <div class="card">
    <h2 class="product-title">Laptop Pro</h2>
    <span class="product-price">$1299</span>
  </div>
  <div class="card">
    <div class="ad-banner">Sponsored Offer</div>
    <a class="cta-link" href="https://example.com/deal">Claim Deal</a>
  </div>
  <div class="card">
    <h2 class="product-title">Tablet Air</h2>
    <span class="product-price">$599</span>
  </div>
  <div class="card">
    <div class="ad-banner">Holiday Promo</div>
    <a class="cta-link" href="https://example.com/holiday">Shop Now</a>
  </div>
</div>`,
    context: DEFAULT_CONTEXT,
    fitConfig: { enableDisjunctiveSchemas: true, similarityThreshold: 0.5 },
    showPanels: { config: true },
  },
  {
    id: 'sais-hdbscan',
    group: 'Alignment & Clustering',
    label: 'SA-IS + HDBSCAN Discovery',
    action: 'extract',
    html: `<div class="products">
  <div class="item"><h3>Item 1</h3><span>$11</span></div>
  <div class="item"><h3>Item 2</h3><span>$22</span></div>
  <div class="item"><h3>Item 3</h3><span>$33</span></div>
  <div class="item"><h3>Item 4</h3><span>$44</span></div>
</div>`,
    context: DEFAULT_CONTEXT,
    fitConfig: { enableSaisSuffixArray: true, enableHdbscanClustering: true },
    showPanels: { config: true },
  },
  {
    id: 'exalg-trinity',
    group: 'Modes & Multi-Doc',
    label: 'EXALG / Trinity Multi-Page',
    action: 'extract',
    html: `<html><body>
  <header class="site-hdr"><a href="/">Shop</a><span>Help</span></header>
  <main class="detail">
    <h1 class="prod-name">Widget Pro</h1>
    <div class="prod-price">$99.00</div>
    <div class="prod-sku">SKU-1001</div>
  </main>
  <footer class="site-ftr">Copyright 2026</footer>
</body></html>`,
    extraHtml: `<html><body>
  <header class="site-hdr"><a href="/">Shop</a><span>Help</span></header>
  <main class="detail">
    <h1 class="prod-name">Gadget Mini</h1>
    <div class="prod-price">$49.50</div>
    <div class="prod-sku">SKU-2002</div>
  </main>
  <footer class="site-ftr">Copyright 2026</footer>
</body></html>
${DOC_SEPARATOR}
<html><body>
  <header class="site-hdr"><a href="/">Shop</a><span>Help</span></header>
  <main class="detail">
    <h1 class="prod-name">Sensor Max</h1>
    <div class="prod-price">$149.00</div>
    <div class="prod-sku">SKU-3003</div>
  </main>
  <footer class="site-ftr">Copyright 2026</footer>
</body></html>`,
    context: DEFAULT_CONTEXT,
    fitConfig: { fitMode: 2, enableMultipageExalgTrinity: true },
    showPanels: { config: true, extraHtml: true },
  },
  {
    id: 'robust-locators',
    group: 'Drift Resilience',
    label: 'Robula+ Robust Locators',
    action: 'extract',
    html: `<html><body>
  <main id="app-main">
    <section class="feed-shell" data-testid="product-grid" aria-label="Featured Products">
      <div class="card"><h2 class="title">Alpha</h2><span class="price">$10</span></div>
      <div class="card"><h2 class="title">Beta</h2><span class="price">$20</span></div>
      <div class="card"><h2 class="title">Gamma</h2><span class="price">$30</span></div>
    </section>
  </main>
</body></html>`,
    extraHtml: `<html><body>
  <div class="new-layout">
    <div class="inner-shell">
      <div class="renamed-grid" data-testid="product-grid" aria-label="Featured Products">
        <div class="card"><h2 class="title">Delta</h2><span class="price">$40</span></div>
        <div class="card"><h2 class="title">Epsilon</h2><span class="price">$50</span></div>
      </div>
    </div>
  </div>
</body></html>`,
    context: DEFAULT_CONTEXT,
    fitConfig: { enableRobustLocators: true },
    showPanels: { config: true, extraHtml: true },
  },
  {
    id: 'bipartite-matching',
    group: 'Drift Resilience',
    label: 'Bipartite Slot Matching',
    action: 'extract',
    html: `<div class="catalog">
  <div class="item">
    <h2 class="title">Alpha</h2>
    <span class="badge">NEW</span>
    <span class="price">$10.00</span>
  </div>
  <div class="item">
    <h2 class="title">Beta</h2>
    <span class="badge">SALE</span>
    <span class="price">$20.00</span>
  </div>
  <div class="item">
    <h2 class="title">Gamma</h2>
    <span class="badge">HOT</span>
    <span class="price">$30.00</span>
  </div>
</div>`,
    extraHtml: `<div class="catalog">
  <div class="item">
    <div class="promo">Flash</div>
    <span class="price">$40.00</span>
    <h2 class="title">Delta</h2>
    <span class="badge">TOP</span>
  </div>
  <div class="item">
    <div class="promo">Deal</div>
    <span class="price">$50.00</span>
    <h2 class="title">Epsilon</h2>
    <span class="badge">VIP</span>
  </div>
</div>`,
    context: DEFAULT_CONTEXT,
    extractOptions: { enableBipartiteSlotMatching: true },
    showPanels: { config: true, extraHtml: true },
  },
  {
    id: 'cetd-distill',
    group: 'Diagnostics, Binding & Distill',
    label: 'CETD Boilerplate Removal',
    action: 'distill-html',
    html: `<html><body>
  <div class="top-nav">
    <a href="/1">Home</a> <a href="/2">News</a> <a href="/3">Sports</a>
    <a href="/4">Tech</a> <a href="/5">Science</a> <a href="/6">Culture</a>
    <a href="/7">Opinion</a> <a href="/8">Video</a> <a href="/9">Podcasts</a>
  </div>
  <article class="main-story">
    <h1>Breakthrough in Deterministic Extraction</h1>
    <p>Researchers demonstrated a linear-time structural parser capable of isolating main article prose from dense navigation chrome without relying on visual rendering engines.</p>
    <p>The composite text density metric evaluates character-to-tag ratios weighted against hyperlink density across nested visual blocks.</p>
  </article>
  <div class="footer-links">
    <a href="/a">Privacy</a> <a href="/b">Terms</a> <a href="/c">Advertise</a>
    <a href="/d">Jobs</a> <a href="/e">Contact</a> <a href="/f">Help</a>
  </div>
</body></html>`,
    context: DEFAULT_CONTEXT,
    distillConfig: { enableCetdBoilerplateRemoval: true },
    showPanels: { config: true },
  },
  {
    id: 'css-modules-collision',
    group: 'CSS, Context & Packs',
    label: 'CSS Modules & @layer Scoping',
    action: 'extract',
    html: `<!DOCTYPE html>
<html>
<head><title>Jobs v1</title></head>
<body>
<aside>
  <section class="sidebar-promo">
    <div class="Promo_box__p1q2r"><p>Hire engineers fast</p><a href="/post">Post a job</a><button type="button">Get Started</button></div>
  </section>
</aside>
<main>
  <div class="JobCard_list__x9y8z">
    <article class="JobCard_root__a1b2c">
      <h2 class="JobCard_title__d3e4f">Senior Systems Engineer</h2>
      <div class="JobCard_box__m3n4o">
        <span class="JobCard_company__g5h6i">HeliosDB</span>
        <span class="JobCard_salary__j7k8l">$195,000</span>
      </div>
    </article>
    <article class="JobCard_root__a1b2c">
      <h2 class="JobCard_title__d3e4f">Compiler Engineer</h2>
      <div class="JobCard_box__m3n4o">
        <span class="JobCard_company__g5h6i">VectorLang</span>
        <span class="JobCard_salary__j7k8l">$210,000</span>
      </div>
    </article>
    <article class="JobCard_root__a1b2c">
      <h2 class="JobCard_title__d3e4f">Kernel Developer</h2>
      <div class="JobCard_box__m3n4o">
        <span class="JobCard_company__g5h6i">NetCore</span>
        <span class="JobCard_salary__j7k8l">$185,000</span>
      </div>
    </article>
  </div>
</main>
</body>
</html>`,
    extraHtml: `<!DOCTYPE html>
<html>
<head><title>Jobs v2</title></head>
<body>
<aside>
  <section class="sidebar-promo">
    <div class="Promo_box__z9y8x"><p>Hire engineers fast</p><a href="/post">Post a job</a><button type="button">Get Started</button></div>
  </section>
</aside>
<main>
  <div class="JobCard_list__k1l2m">
    <article class="JobCard_root__q1w2e">
      <h2 class="JobCard_title__r3t4y">Distributed Systems Lead</h2>
      <div class="JobCard_box__u5i6o">
        <span class="JobCard_company__p7a8s">AtlasKV</span>
        <span class="JobCard_salary__d9f0g">$225,000</span>
      </div>
    </article>
    <article class="JobCard_root__q1w2e">
      <h2 class="JobCard_title__r3t4y">Storage Engine Engineer</h2>
      <div class="JobCard_box__u5i6o">
        <span class="JobCard_company__p7a8s">ChronosDB</span>
        <span class="JobCard_salary__d9f0g">$205,000</span>
      </div>
    </article>
  </div>
</main>
</body>
</html>`,
    css: `@layer components {
  .JobCard_root__a1b2c, .JobCard_root__q1w2e { display: flex; flex-direction: column; padding: 16px; border: 1px solid #e2e8f0; border-radius: 6px; background-color: #ffffff; }
  @supports (display: grid) {
    .JobCard_list__x9y8z, .JobCard_list__k1l2m { display: grid; gap: 16px; }
  }
  .JobCard_title__d3e4f, .JobCard_title__r3t4y { font-size: 18px; font-weight: 700; color: #0f172a; }
  .JobCard_company__g5h6i, .JobCard_company__p7a8s { font-size: 14px; font-weight: 600; color: #334155; }
  .JobCard_salary__j7k8l, .JobCard_salary__d9f0g { font-size: 14px; font-weight: 600; color: #059669; }
}
.Promo_box__p1q2r, .Promo_box__z9y8x, .JobCard_box__m3n4o, .JobCard_box__u5i6o {
  display: flex; padding: 12px; border: 1px solid #cbd5e1; background-color: #f8fafc;
}`,
    context: DEFAULT_CONTEXT,
    fitConfig: { enableCssCanonicalization: true },
    showPanels: { config: true, extraHtml: true, css: true },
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
