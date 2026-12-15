"""Sample Python scraper using Eidos to induce and export a full-page template.

Targets https://books.toscrape.com/ (a public scraping sandbox) using only
the Python standard library for HTTP and HTML link discovery, plus `eidos`
with `enable_iterative_full_page=True` to induce a full-page HTML skeleton
preserving `<head>` metadata alongside spliced repeating regions.
"""

from __future__ import annotations

import argparse
from html.parser import HTMLParser
import json
from pathlib import Path
import sys
from typing import Any
from urllib.error import HTTPError, URLError
from urllib.parse import urljoin
from urllib.request import Request, urlopen

import eidos

PAGE_URL_TEMPLATE = "https://books.toscrape.com/catalogue/page-{page}.html"
USER_AGENT = "EidosExampleScraper/1.0 (+https://github.com/html-suite/eidos)"


class _LinkAndSeedParser(HTMLParser):
    """Discover stylesheet URLs and a few sample title/price seeds from page HTML."""

    def __init__(self, base_url: str) -> None:
        super().__init__()
        self.base_url = base_url
        self.stylesheet_urls: list[str] = []
        self.titles: list[str] = []
        self.prices: list[str] = []
        self._in_price = False

    def handle_starttag(self, tag: str, attrs: list[tuple[str, str | None]]) -> None:
        attr_map = dict(attrs)
        if tag == "link":
            rel = (attr_map.get("rel") or "").lower().split()
            href = attr_map.get("href")
            if "stylesheet" in rel and href:
                self.stylesheet_urls.append(urljoin(self.base_url, href))
        elif tag == "a" and "title" in attr_map and attr_map["title"]:
            if len(self.titles) < 3:
                self.titles.append(attr_map["title"].strip())
        elif tag == "p":
            classes = (attr_map.get("class") or "").split()
            if "price_color" in classes and len(self.prices) < 3:
                self._in_price = True

    def handle_data(self, data: str) -> None:
        if self._in_price:
            text = data.strip()
            if text:
                self.prices.append(text)
            self._in_price = False


def fetch_url(url: str, timeout: float = 15.0) -> bytes:
    """Fetch raw bytes from a URL with a descriptive User-Agent."""
    req = Request(url, headers={"User-Agent": USER_AGENT})
    with urlopen(req, timeout=timeout) as resp:
        return resp.read()


def discover_stylesheets_and_seeds(
    html_bytes: bytes,
    page_url: str,
) -> tuple[list[str], dict[str, list[str]]]:
    """Extract linked stylesheet URLs and initial labeled seeds from a page."""
    parser = _LinkAndSeedParser(page_url)
    parser.feed(html_bytes.decode("utf-8", errors="replace"))

    seeds: dict[str, list[str]] = {}
    if parser.titles:
        seeds["title"] = parser.titles
    if parser.prices:
        seeds["price"] = parser.prices
    return parser.stylesheet_urls, seeds


def fetch_stylesheets(urls: list[str], timeout: float) -> list[bytes]:
    """Download unique stylesheet buffers, skipping any that fail."""
    seen: set[str] = set()
    buffers: list[bytes] = []
    for url in urls:
        if url in seen:
            continue
        seen.add(url)
        try:
            buffers.append(fetch_url(url, timeout=timeout))
        except (HTTPError, URLError) as exc:
            print(f"[warn] Failed to fetch stylesheet {url}: {exc}", file=sys.stderr)
    return buffers


def run_pipeline(args: argparse.Namespace) -> int:
    """Fetch training pages, fit a full-page Eidos model, export template, and extract."""
    out_dir: Path = args.out_dir
    out_dir.mkdir(parents=True, exist_ok=True)

    train_urls = [PAGE_URL_TEMPLATE.format(page=p) for p in args.train_pages]
    print(f"Fetching {len(train_urls)} training page(s)...")
    train_htmls = [fetch_url(url, timeout=args.timeout) for url in train_urls]

    css_urls, seeds = discover_stylesheets_and_seeds(train_htmls[0], train_urls[0])
    print(f"Discovered labeled seeds: {list(seeds.keys())}")

    css_buffers: list[bytes] = []
    css_store = None
    if args.use_css:
        if not eidos.has_css_signatures():
            print("[warn] --use-css requested, but Eidos was built without Lexbor CSS support.")
        else:
            css_buffers = fetch_stylesheets(css_urls, timeout=args.timeout)
            if css_buffers:
                print(f"Analyzing {len(css_buffers)} stylesheet(s) with Eidos CSS...")
                css_store = eidos.css_analyze(css_buffers, train_htmls)

    dialect = (
        eidos.TemplateDialect.MUSTACHE
        if args.dialect == "mustache"
        else eidos.TemplateDialect.JINJA2
    )
    template_ext = "mustache" if args.dialect == "mustache" else "j2"

    try:
        fit_kwargs: dict[str, Any] = {
            "enable_iterative_full_page": True,
            "labeled_seeds": seeds,
        }
        if css_store is not None:
            fit_kwargs["css_buffers"] = css_buffers
            fit_kwargs["css_store"] = css_store
            fit_kwargs["enable_css_canonicalization"] = True

        print("Fitting Eidos full-page template model...")
        with eidos.fit_html(train_htmls, **fit_kwargs) as model:
            rules = model.save_rules()
            rules_path = out_dir / "rules.json"
            rules_path.write_text(json.dumps(rules, indent=2), encoding="utf-8")
            print(f"Saved induced rules -> {rules_path}")

            full_page_template = model.emit_template(dialect)
            template_path = out_dir / f"full_page_template.{template_ext}"
            template_path.write_text(full_page_template, encoding="utf-8")
            print(f"Saved full-page {args.dialect} template -> {template_path}")

        print(f"Reloading rules from {rules_path} and extracting unseen page(s)...")
        all_results: list[dict[str, Any]] = []
        with eidos.load_rules(rules_path.read_text(encoding="utf-8")) as reloaded:
            for page_num in args.extract_pages:
                url = PAGE_URL_TEMPLATE.format(page=page_num)
                html = fetch_url(url, timeout=args.timeout)
                extract_kwargs: dict[str, Any] = {}
                if css_store is not None:
                    extract_kwargs["css_buffers"] = css_buffers
                    extract_kwargs["css_store"] = css_store

                result = reloaded.extract_html_diagnostics(html, **extract_kwargs)
                records = result.get("records", [])
                regions = result.get("regions", [])
                diagnostics = result.get("diagnostics", {})
                region_summary = {
                    reg.get("name", f"region_{idx}"): len(reg.get("records", []))
                    for idx, reg in enumerate(regions)
                }
                print(
                    f"Page {page_num} ({url}): "
                    f"{len(records)} page record(s), regions={region_summary}"
                )
                all_results.append(
                    {
                        "page": page_num,
                        "url": url,
                        "record_count": len(records),
                        "region_counts": region_summary,
                        "diagnostics": diagnostics,
                        "records": records,
                        "regions": regions,
                    }
                )

        records_path = out_dir / "records.json"
        records_path.write_text(json.dumps(all_results, indent=2, ensure_ascii=False), encoding="utf-8")
        print(f"Saved extracted records & regions -> {records_path}")

        if all_results and all_results[0]["records"]:
            print("\nSample page-level record:")
            print(json.dumps(all_results[0]["records"][0], indent=2, ensure_ascii=False))
    finally:
        if css_store is not None:
            css_store.close()

    return 0


def parse_args(argv: list[str] | None = None) -> argparse.Namespace:
    parser = argparse.ArgumentParser(
        description="Scrape books.toscrape.com and export a full-page Eidos template.",
    )
    parser.add_argument(
        "--train-pages",
        type=int,
        nargs="+",
        default=[1, 2],
        help="Catalog page numbers used to induce the template (default: 1 2).",
    )
    parser.add_argument(
        "--extract-pages",
        type=int,
        nargs="+",
        default=[3],
        help="Unseen catalog page numbers to extract data from (default: 3).",
    )
    parser.add_argument(
        "--out-dir",
        type=Path,
        default=Path("examples/output_full_page"),
        help="Directory to write rules.json, full_page_template.*, and records.json.",
    )
    parser.add_argument(
        "--dialect",
        choices=["jinja2", "mustache"],
        default="jinja2",
        help="Template dialect to emit (default: jinja2).",
    )
    parser.add_argument(
        "--use-css",
        action="store_true",
        help="Fetch linked stylesheets and enable Eidos CSS signature analysis (Lexbor builds).",
    )
    parser.add_argument(
        "--timeout",
        type=float,
        default=15.0,
        help="HTTP request timeout in seconds (default: 15.0).",
    )
    return parser.parse_args(argv)


def main() -> int:
    args = parse_args()
    try:
        return run_pipeline(args)
    except (HTTPError, URLError) as exc:
        print(f"[error] Network failure: {exc}", file=sys.stderr)
        return 1


if __name__ == "__main__":
    raise SystemExit(main())
