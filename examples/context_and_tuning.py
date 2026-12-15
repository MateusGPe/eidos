"""Comprehensive Eidos configuration, i18n, regex, Aho-Corasick, and tuning example.

Demonstrates how to customize Eidos's runtime behavior without modifying C++ code:

1. Isolated ``eidos.Context`` vs. ``eidos.Context.global_context()``.
2. Programmatic context mutation (``set_list``, ``add_list_item``,
   ``set_map_entry``, ``set_float``, ``set_uint``) for:
   - i18n currencies, purchase cues (Aho-Corasick + RE2 regexes), and
     non-price number exclusions (Aho-Corasick + RE2 regexes).
   - Custom class & attribute filters (exact, prefix, substring, and RE2
     regexes for generic/utility/non-semantic/transient/hashed classes and
     analytics/plumbing attributes).
   - Slot naming maps (``tag_slot_names``, ``type_slot_names``) and
     CSS class classifier heuristics.
3. JSON overlay configuration (``load_json(..., merge=True)``, ``save_json()``,
   ``reset()``) for ``type_pattern_regexes``, ``default_slot_name``, and
   layering a Japanese (``ja-JP``) i18n pack onto a Portuguese (``pt-BR``) base.
4. Fine-tuning ``eidos.FitConfig``, ``eidos.DiagConfig``, and
   ``eidos.DistillConfig`` (plus ``eidos.CssConfig`` when Lexbor CSS signatures
   are enabled).
5. Before-vs-after extraction and diagnostics comparison on deterministic,
   offline ``pt-BR`` and ``ja-JP`` e-commerce HTML fixtures.
"""

from __future__ import annotations

import argparse
import json
from pathlib import Path
from typing import Any

import eidos

# ---------------------------------------------------------------------------
# Offline deterministic HTML fixtures (pt-BR and ja-JP e-commerce listings)
# ---------------------------------------------------------------------------

PT_BR_TRAIN_HTML_1 = """<!doctype html>
<html lang="pt-BR">
<head><meta charset="utf-8"><title>Loja Exemplo - Ofertas</title></head>
<body>
  <main class="u-pad-16 grid-col-12">
    <section class="vitrine-produtos" data-trk-section="home-grid">
      <article class="card-produto sc-9a8b7c6d is-promo-ativa" data-trk-id="p1" x-telemetry-slot="1">
        <a class="link-produto" href="/produto/cafeteira-espresso">
          <h2 class="titulo-produto">Cafeteira Espresso Inox</h2>
        </a>
        <div class="preco-box">
          <span class="preco-atual">R$ 549,90</span>
          <span class="parcelamento">em até 10x sem juros de R$ 54,99</span>
        </div>
        <div class="avaliacao-box">4,8/5 estrelas</div>
        <button class="btn-acao js-hook-buy">Comprar agora</button>
      </article>
      <article class="card-produto sc-1f2e3d4c" data-trk-id="p2" x-telemetry-slot="2">
        <a class="link-produto" href="/produto/moedor-graos">
          <h2 class="titulo-produto">Moedor de Grãos Elétrico</h2>
        </a>
        <div class="preco-box">
          <span class="preco-atual">R$ 189,00</span>
          <span class="parcelamento">em até 6x sem juros de R$ 31,50</span>
        </div>
        <div class="avaliacao-box">4,6/5 estrelas</div>
        <button class="btn-acao js-hook-buy">Comprar agora</button>
      </article>
      <article class="card-produto sc-5a4b3c2d anim-fade-in" data-trk-id="p3" x-telemetry-slot="3">
        <a class="link-produto" href="/produto/chaleira-bico-ganso">
          <h2 class="titulo-produto">Chaleira Bico de Ganso 1L</h2>
        </a>
        <div class="preco-box">
          <span class="preco-atual">R$ 229,50</span>
          <span class="parcelamento">em até 8x sem juros de R$ 28,68</span>
        </div>
        <div class="avaliacao-box">4,9/5 estrelas</div>
        <button class="btn-acao js-hook-buy">Comprar agora</button>
      </article>
    </section>
  </main>
</body>
</html>
"""

PT_BR_TRAIN_HTML_2 = """<!doctype html>
<html lang="pt-BR">
<head><meta charset="utf-8"><title>Loja Exemplo - Página 2</title></head>
<body>
  <main class="u-pad-16 grid-col-12">
    <section class="vitrine-produtos" data-trk-section="home-grid">
      <article class="card-produto sc-7788aabb" data-trk-id="p4" x-telemetry-slot="1">
        <a class="link-produto" href="/produto/prensa-francesa">
          <h2 class="titulo-produto">Prensa Francesa Vidro 600ml</h2>
        </a>
        <div class="preco-box">
          <span class="preco-atual">R$ 119,90</span>
          <span class="parcelamento">em até 4x sem juros de R$ 29,97</span>
        </div>
        <div class="avaliacao-box">4,7/5 estrelas</div>
        <button class="btn-acao js-hook-buy">Comprar agora</button>
      </article>
      <article class="card-produto sc-ccddee11 is-promo-ativa" data-trk-id="p5" x-telemetry-slot="2">
        <a class="link-produto" href="/produto/balanca-precisao">
          <h2 class="titulo-produto">Balança Digital de Precisão</h2>
        </a>
        <div class="preco-box">
          <span class="preco-atual">R$ 149,00</span>
          <span class="parcelamento">em até 5x sem juros de R$ 29,80</span>
        </div>
        <div class="avaliacao-box">4,5/5 estrelas</div>
        <button class="btn-acao js-hook-buy">Comprar agora</button>
      </article>
      <article class="card-produto sc-22334455" data-trk-id="p6" x-telemetry-slot="3">
        <a class="link-produto" href="/produto/filtro-inox">
          <h2 class="titulo-produto">Filtro Reutilizável Inox</h2>
        </a>
        <div class="preco-box">
          <span class="preco-atual">R$ 79,90</span>
          <span class="parcelamento">em até 2x sem juros de R$ 39,95</span>
        </div>
        <div class="avaliacao-box">4,4/5 estrelas</div>
        <button class="btn-acao js-hook-buy">Comprar agora</button>
      </article>
    </section>
  </main>
</body>
</html>
"""

PT_BR_TEST_HTML = """<!doctype html>
<html lang="pt-BR">
<head><meta charset="utf-8"><title>Loja Exemplo - Página 3</title></head>
<body>
  <main class="u-pad-16 grid-col-12">
    <section class="vitrine-produtos" data-trk-section="home-grid">
      <article class="card-produto sc-deadbeef is-promo-ativa" data-trk-id="p7" x-telemetry-slot="1">
        <a class="link-produto" href="/produto/termometro-culinario">
          <h2 class="titulo-produto">Termômetro Culinário Digital</h2>
        </a>
        <div class="preco-box">
          <span class="preco-atual">R$ 64,90</span>
          <span class="parcelamento">em até 2x sem juros de R$ 32,45</span>
        </div>
        <div class="avaliacao-box">4,6/5 estrelas</div>
        <button class="btn-acao js-hook-buy">Comprar agora</button>
      </article>
      <article class="card-produto sc-cafe1234" data-trk-id="p8" x-telemetry-slot="2">
        <a class="link-produto" href="/produto/espumador-leite">
          <h2 class="titulo-produto">Espumador de Leite Portátil</h2>
        </a>
        <div class="preco-box">
          <span class="preco-atual">R$ 89,90</span>
          <span class="parcelamento">em até 3x sem juros de R$ 29,96</span>
        </div>
        <div class="avaliacao-box">4,8/5 estrelas</div>
        <button class="btn-acao js-hook-buy">Comprar agora</button>
      </article>
    </section>
  </main>
</body>
</html>
"""

JA_JP_TRAIN_HTML_1 = """<!doctype html>
<html lang="ja">
<head><meta charset="utf-8"><title>ショップ例 - 特集</title></head>
<body>
  <main class="u-pad-16">
    <section class="item-list" data-gtm-zone="search">
      <div class="item-card css-1a2b3c4d state--selected" data-trk-id="j1">
        <a class="item-link" href="/item/matcha-whisk"><h3 class="item-title">宇治抹茶 茶筅セット</h3></a>
        <span class="item-price">3,980円</span>
        <span class="item-points">398pt還元</span>
        <button class="btn-cart">カートに入れる</button>
      </div>
      <div class="item-card css-5e6f7a8b" data-trk-id="j2">
        <a class="item-link" href="/item/kyusu-teapot"><h3 class="item-title">常滑焼 急須 300ml</h3></a>
        <span class="item-price">4,500円</span>
        <span class="item-points">450pt還元</span>
        <button class="btn-cart">カートに入れる</button>
      </div>
      <div class="item-card css-9c0d1e2f" data-trk-id="j3">
        <a class="item-link" href="/item/yunomi-cup"><h3 class="item-title">美濃焼 湯呑み ペア</h3></a>
        <span class="item-price">2,400円</span>
        <span class="item-points">240pt還元</span>
        <button class="btn-cart">カートに入れる</button>
      </div>
    </section>
  </main>
</body>
</html>
"""

JA_JP_TRAIN_HTML_2 = """<!doctype html>
<html lang="ja">
<head><meta charset="utf-8"><title>ショップ例 - ページ2</title></head>
<body>
  <main class="u-pad-16">
    <section class="item-list" data-gtm-zone="search">
      <div class="item-card css-aa11bb22" data-trk-id="j4">
        <a class="item-link" href="/item/chawan-bowl"><h3 class="item-title">黒楽 抹茶碗</h3></a>
        <span class="item-price">6,200円</span>
        <span class="item-points">620pt還元</span>
        <button class="btn-cart">カートに入れる</button>
      </div>
      <div class="item-card css-cc33dd44 state--selected" data-trk-id="j5">
        <a class="item-link" href="/item/tea-caddy"><h3 class="item-title">桜皮細工 茶筒</h3></a>
        <span class="item-price">3,200円</span>
        <span class="item-points">320pt還元</span>
        <button class="btn-cart">カートに入れる</button>
      </div>
      <div class="item-card css-ee55ff66" data-trk-id="j6">
        <a class="item-link" href="/item/tetsubin-kettle"><h3 class="item-title">南部鉄器 鉄瓶 1.2L</h3></a>
        <span class="item-price">12,800円</span>
        <span class="item-points">1,280pt還元</span>
        <button class="btn-cart">カートに入れる</button>
      </div>
    </section>
  </main>
</body>
</html>
"""

JA_JP_TEST_HTML = """<!doctype html>
<html lang="ja">
<head><meta charset="utf-8"><title>ショップ例 - ページ3</title></head>
<body>
  <main class="u-pad-16">
    <section class="item-list" data-gtm-zone="search">
      <div class="item-card css-11223344" data-trk-id="j7">
        <a class="item-link" href="/item/hojicha-pack"><h3 class="item-title">京都産 棒ほうじ茶 100g</h3></a>
        <span class="item-price">1,180円</span>
        <span class="item-points">118pt還元</span>
        <button class="btn-cart">カートに入れる</button>
      </div>
      <div class="item-card css-55667788 state--selected" data-trk-id="j8">
        <a class="item-link" href="/item/bamboo-tray"><h3 class="item-title">竹製 お盆 トレイ</h3></a>
        <span class="item-price">2,750円</span>
        <span class="item-points">275pt還元</span>
        <button class="btn-cart">カートに入れる</button>
      </div>
    </section>
  </main>
</body>
</html>
"""


def build_customized_context() -> eidos.Context:
    """Create an isolated Context demonstrating every context configuration knob."""
    # Use `eidos.Context()` for an isolated context (or `eidos.Context.global_context()`
    # to mutate process-wide defaults). Call `ctx.reset()` anytime to restore defaults.
    ctx = eidos.Context()

    # -----------------------------------------------------------------------
    # 1. i18n Currency, Purchase Cues (Aho-Corasick + RE2), & Price Exclusions
    # -----------------------------------------------------------------------
    # Exact/substring cues are compiled into an Aho-Corasick automaton;
    # *_regexes are compiled into RE2 regex sets.
    ctx.add_list_item("currency_prefixes", "R$")
    ctx.add_list_item("currency_prefixes", "BRL")
    ctx.add_list_item("purchase_cues", "comprar agora")
    ctx.add_list_item("purchase_cues", "adicionar ao carrinho")
    ctx.add_list_item("purchase_cue_regexes", r"(?i)\b(comprar|adquirir)\b")

    # Prevent installment/loyalty numbers from being misclassified as prices
    ctx.add_list_item("non_price_number_exclusions", "sem juros")
    ctx.add_list_item("non_price_number_exclusions", "parcela")
    ctx.add_list_item("non_price_number_exclusion_regexes", r"(?i)\b\d+x\s+sem\s+juros\b")

    # Minimum fraction of matching values required to infer a typed slot
    ctx.set_float("type_inference_min_ratio", 0.65)

    # -----------------------------------------------------------------------
    # 2. Custom Class & Attribute Filters (Exact, Prefix, Substring, RE2)
    # -----------------------------------------------------------------------
    # Generic / utility / non-semantic classes ignored during structural signatures
    ctx.add_list_item("generic_classes", "card-wrapper")
    ctx.add_list_item("utility_class_prefixes", "u-")
    ctx.add_list_item("non_semantic_class_prefixes", "grid-col-")
    ctx.add_list_item("non_semantic_exact_classes", "vitrine-produtos")
    ctx.add_list_item("non_semantic_class_regexes", r"^col-(xs|sm|md|lg)-\d+$")

    # Transient UI state & animation classes (Aho-Corasick + RE2)
    ctx.add_list_item("transient_state_classes", "is-promo-ativa")
    ctx.add_list_item("transient_state_class_prefixes", "js-hook-")
    ctx.add_list_item("transient_state_class_substrings", "state--")
    ctx.add_list_item("transient_state_class_regexes", r"^anim-[a-z0-9-]+$")

    # Custom CSS-in-JS / bundler hashed class regexes
    ctx.add_list_item("hashed_class_regexes", r"^sc-[0-9a-f]{8}$")
    ctx.add_list_item("hashed_class_regexes", r"^css-[0-9a-z]{6,}$")

    # Plumbing & analytics attributes stripped from template signatures
    ctx.add_list_item("plumbing_exact_attrs", "x-telemetry-slot")
    ctx.add_list_item("analytics_attr_prefixes", "data-trk-")
    ctx.add_list_item("analytics_attr_regexes", r"^data-gtm-[a-z0-9-]+$")

    # -----------------------------------------------------------------------
    # 3. Slot Naming Maps & CSS Classifier Heuristics
    # -----------------------------------------------------------------------
    ctx.set_map_entry("tag_slot_names", "h2", "product_title")
    ctx.set_map_entry("tag_slot_names", "h3", "product_title")
    ctx.set_map_entry("type_slot_names", "CURRENCY", "price")
    ctx.set_map_entry("type_slot_names", "RATING", "rating")

    ctx.add_list_item("css_short_semantic_tokens", "btn")
    ctx.add_list_item("css_semantic_prefixes", "vitrine-")
    ctx.add_list_item("css_hash_prefixes", "sc-")
    ctx.add_list_item("css_semantic_bigrams", "pr")
    ctx.set_float("css_obfuscation_threshold", 0.72)
    ctx.set_uint("css_min_hash_length", 6)
    ctx.set_uint("css_max_utility_length", 4)

    # -----------------------------------------------------------------------
    # 4. JSON Overlay: type_pattern_regexes, default_slot_name, & ja-JP pack
    # -----------------------------------------------------------------------
    # Keys not exposed as individual setters (`type_pattern_regexes` and
    # `default_slot_name`) and bulk i18n overlays are loaded via `load_json(..., merge=True)`.
    overlay: dict[str, Any] = {
        "default_slot_name": "campo",
        "currency_prefixes": ["¥", "円"],
        "purchase_cues": ["カートに入れる", "今すぐ購入"],
        "purchase_cue_regexes": [r"カートに入.+"],
        "non_price_number_exclusions": ["ポイント", "還元"],
        "non_price_number_exclusion_regexes": [r"\d[\d,]*pt還元"],
        "type_pattern_regexes": {
            "CURRENCY": [
                r"^\s*R\$\s*\d[\d.]*,\d{2}\s*$",
                r"^\s*\d[\d,]*円\s*$",
            ],
            "RATING": [
                r"\d[,.]\d\s*/\s*5\s*estrelas",
            ],
            "DATE": [
                r"\b\d{2}/\d{2}/\d{4}\b",
            ],
        },
    }
    if not ctx.load_json(json.dumps(overlay), merge=True):
        raise RuntimeError("Failed to load JSON context overlay")

    return ctx


def build_fit_config(labeled_seeds: dict[str, list[str]]) -> eidos.FitConfig:
    """Construct a FitConfig illustrating all induction fine-tuning knobs."""
    cfg = eidos.FitConfig()
    # Structural similarity & SimHash clustering thresholds
    cfg.similarity_threshold = 0.78
    cfg.simhash_max_hamming = 4
    cfg.ignore_hashed_classes = True
    cfg.min_slot_entropy = 0.15

    # Supervised guidance (wanted_seeds & labeled_seeds)
    cfg.wanted_seeds = []
    cfg.labeled_seeds = labeled_seeds

    # Pipeline stage toggles
    cfg.enable_wrapper_contraction = True
    cfg.enable_dbscan_clustering = True
    cfg.enable_token_lcs = True
    cfg.enable_partial_tree_alignment = True
    cfg.enable_minhash_lsh = True
    cfg.enable_weighted_stm = True
    cfg.enable_landmark_anchoring = True
    cfg.enable_context_propagation = True

    # Region selection & attribute handling
    cfg.fit_mode = eidos.FitMode.LIST
    cfg.top_k_regions = 1
    cfg.keep_all_attrs = False
    cfg.enable_css_canonicalization = False
    cfg.enable_iterative_full_page = False
    return cfg


def build_diag_config() -> eidos.DiagConfig:
    """Construct a DiagConfig illustrating extraction quality thresholds."""
    diag = eidos.DiagConfig()
    diag.min_required_fill_rate = 0.80
    diag.min_type_conformance = 0.80
    diag.max_simhash_hamming = 6
    diag.min_record_count = 2
    diag.max_cardinality_drop_ratio = 0.50
    return diag


def run_pipeline(
    label: str,
    train_docs: list[str],
    test_doc: str,
    fit_cfg: eidos.FitConfig,
    diag_cfg: eidos.DiagConfig,
    ctx: eidos.Context | None,
) -> dict[str, Any]:
    """Fit on training pages, extract with diagnostics on test page, and summarize."""
    with eidos.fit_html(train_docs, config=fit_cfg, context=ctx) as model:
        diag_payload = json.loads(model.extract_html_with_diagnostics(test_doc, diag_config=diag_cfg))
        rules = json.loads(model.save_rules_json())
        records = diag_payload.get("records", [])
        diagnostics = diag_payload.get("diagnostics", {})
        print(f"\n=== {label} ===")
        print(f"Records extracted: {len(records)}")
        print(f"Diagnostics: {json.dumps(diagnostics, ensure_ascii=False)}")
        if records:
            print(f"Sample record[0]: {json.dumps(records[0], ensure_ascii=False)}")
        return {"records": records, "diagnostics": diagnostics, "rules": rules}


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(
        description="Demonstrate Eidos Context, i18n, regex/Aho-Corasick, and Fit/Diag tuning."
    )
    parser.add_argument(
        "--out-dir",
        type=Path,
        default=None,
        help="Optional directory to write context.json, rules, and extracted records.",
    )
    args = parser.parse_args(argv)

    diag_cfg = build_diag_config()

    # 1. Baseline with default context and minimal FitConfig
    default_fit = eidos.FitConfig()
    pt_before = run_pipeline(
        "pt-BR BEFORE (default Context & FitConfig)",
        [PT_BR_TRAIN_HTML_1, PT_BR_TRAIN_HTML_2],
        PT_BR_TEST_HTML,
        default_fit,
        diag_cfg,
        ctx=None,
    )
    ja_before = run_pipeline(
        "ja-JP BEFORE (default Context & FitConfig)",
        [JA_JP_TRAIN_HTML_1, JA_JP_TRAIN_HTML_2],
        JA_JP_TEST_HTML,
        default_fit,
        diag_cfg,
        ctx=None,
    )

    # 2. Customized isolated Context + tuned FitConfig
    with build_customized_context() as ctx:
        pt_fit = build_fit_config(
            {
                "title": ["Cafeteira Espresso Inox", "Prensa Francesa Vidro 600ml"],
                "price": ["R$ 549,90", "R$ 119,90"],
                "rating": ["4,8/5 estrelas", "4,7/5 estrelas"],
            }
        )
        pt_after = run_pipeline(
            "pt-BR AFTER (customized Context & tuned FitConfig)",
            [PT_BR_TRAIN_HTML_1, PT_BR_TRAIN_HTML_2],
            PT_BR_TEST_HTML,
            pt_fit,
            diag_cfg,
            ctx=ctx,
        )

        ja_fit = build_fit_config(
            {
                "title": ["宇治抹茶 茶筅セット", "黒楽 抹茶碗"],
                "price": ["3,980円", "6,200円"],
            }
        )
        ja_after = run_pipeline(
            "ja-JP AFTER (customized Context & tuned FitConfig)",
            [JA_JP_TRAIN_HTML_1, JA_JP_TRAIN_HTML_2],
            JA_JP_TEST_HTML,
            ja_fit,
            diag_cfg,
            ctx=ctx,
        )

        # Demonstrate DistillConfig & CssConfig availability
        distill_cfg = eidos.DistillConfig()
        distill_cfg.top_k_containers = 2
        distill_cfg.max_instances_per_container = 3
        distill_cfg.format = eidos.DistillFormat.HTML
        distilled = eidos.distill_html(PT_BR_TEST_HTML, config=distill_cfg, context=ctx)
        print(f"\nDistilled pt-BR preview length: {len(distilled)} chars")

        if eidos.has_css_signatures():
            css_cfg = eidos.CssConfig()
            css_cfg.detect_minified = True
            print(f"CSS signatures enabled (detect_minified={css_cfg.detect_minified})")

        saved_ctx_json = ctx.save_json()

        if args.out_dir is not None:
            args.out_dir.mkdir(parents=True, exist_ok=True)
            (args.out_dir / "context.json").write_text(saved_ctx_json, encoding="utf-8")
            (args.out_dir / "pt_br_rules.json").write_text(
                json.dumps(pt_after["rules"], indent=2, ensure_ascii=False), encoding="utf-8"
            )
            (args.out_dir / "ja_jp_rules.json").write_text(
                json.dumps(ja_after["rules"], indent=2, ensure_ascii=False), encoding="utf-8"
            )
            (args.out_dir / "records.json").write_text(
                json.dumps(
                    {
                        "pt_br_before": pt_before["records"],
                        "pt_br_after": pt_after["records"],
                        "ja_jp_before": ja_before["records"],
                        "ja_jp_after": ja_after["records"],
                    },
                    indent=2,
                    ensure_ascii=False,
                ),
                encoding="utf-8",
            )
            print(f"Wrote artifacts to {args.out_dir}")

    return 0


if __name__ == "__main__":
    raise SystemExit(main())
