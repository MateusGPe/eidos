"""Optional URL and browser-DOM adapters for Eidos (zero mandatory dependencies)."""

from __future__ import annotations

from typing import Any
from urllib.request import Request, urlopen

from . import Model, fit_html


def fetch_url_html(
    url: str,
    *,
    timeout: float = 15.0,
    headers: dict[str, str] | None = None,
) -> bytes:
    """Fetch HTML bytes from a URL using stdlib urllib.request."""
    req_headers = {"User-Agent": "eidos-python/0.1"}
    if headers:
        req_headers.update(headers)
    req = Request(url, headers=req_headers)
    with urlopen(req, timeout=timeout) as resp:  # noqa: S310
        return bytes(resp.read())


def fit_url(
    urls: str | list[str],
    *,
    timeout: float = 15.0,
    headers: dict[str, str] | None = None,
    **fit_kwargs: Any,
) -> Model:
    """Fetch one or more URLs and fit an Eidos Model."""
    url_list = [urls] if isinstance(urls, str) else list(urls)
    docs = [fetch_url_html(u, timeout=timeout, headers=headers) for u in url_list]
    return fit_html(docs, **fit_kwargs)


def extract_url(
    model: Model,
    url: str,
    *,
    timeout: float = 15.0,
    headers: dict[str, str] | None = None,
    normalize_values: bool = False,
    base_url: str | None = None,
    **extract_kwargs: Any,
) -> str:
    """Fetch a URL and run model.extract_html_json (defaulting base_url to url when normalizing)."""
    html = fetch_url_html(url, timeout=timeout, headers=headers)
    eff_base = url if (normalize_values and base_url is None) else base_url
    return model.extract_html_json(
        html,
        normalize_values=normalize_values,
        base_url=eff_base,
        **extract_kwargs,
    )


def fit_playwright(pages: Any, **fit_kwargs: Any) -> Model:
    """Fit an Eidos Model from one or more Playwright Page objects (via page.content())."""
    page_list = pages if isinstance(pages, (list, tuple)) else [pages]
    docs = [p.content() for p in page_list]
    return fit_html(docs, **fit_kwargs)


def extract_playwright(
    model: Model,
    page: Any,
    *,
    normalize_values: bool = False,
    base_url: str | None = None,
    **extract_kwargs: Any,
) -> str:
    """Extract structured JSON from a live Playwright Page object."""
    html = page.content()
    eff_base = getattr(page, "url", None) if (normalize_values and base_url is None) else base_url
    return model.extract_html_json(
        html,
        normalize_values=normalize_values,
        base_url=eff_base,
        **extract_kwargs,
    )
