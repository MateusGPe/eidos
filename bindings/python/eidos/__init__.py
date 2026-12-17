"""Eidos: Deterministic HTML Template Induction & Structured Extraction Engine."""

from __future__ import annotations

from importlib.metadata import PackageNotFoundError, version as _pkg_version
import json
from typing import Any

try:
    __version__ = _pkg_version("eidos-html")
except PackageNotFoundError:  # pragma: no cover
    __version__ = "0.1.1rc1"

from . import _eidos_py
from ._eidos_py import (
    Context,
    DiagConfig,
    DistillConfig,
    DistillFormat,
    Document,
    FitConfig,
    FitMode,
    Model,
    SchemaFormat,
    TemplateDialect,
    available_languages,
    available_toolkits,
    has_css_signatures,
    load_rules_json,
)

if has_css_signatures():
    from ._eidos_py import CssConfig, CssStore, css_analyze as _raw_css_analyze
else:  # pragma: no cover
    CssConfig = None  # type: ignore[assignment,misc]
    CssStore = None  # type: ignore[assignment,misc]
    _raw_css_analyze = None  # type: ignore[assignment]


def _merge_config(cls: type[Any], config: Any | None, kwargs: dict[str, Any]) -> Any:
    if config is None:
        return cls(**kwargs)
    if not kwargs:
        return config
    merged = cls()
    for attr in dir(config):
        if attr.startswith("_"):
            continue
        val = getattr(config, attr)
        if not callable(val):
            setattr(merged, attr, val)
    for k, v in kwargs.items():
        if not hasattr(merged, k):
            raise TypeError(f"{cls.__name__}() got an unexpected keyword argument {k!r}")
        setattr(merged, k, v)
    return merged


def _css_kwargs(
    css_store: Any | None,
    css_config: Any | None,
    css_store_json: str | bytes | None,
) -> dict[str, Any]:
    if has_css_signatures():
        return {
            "css_store": css_store,
            "css_config": css_config,
            "css_store_json": css_store_json,
        }
    if css_store is not None or css_config is not None or css_store_json:
        raise RuntimeError("CSS store/config requires Lexbor backend")
    return {"css_store_json": css_store_json}


def fit_html(
    html_docs: list[str | bytes],
    config: FitConfig | None = None,
    *,
    context: Context | None = None,
    css_buffers: list[str | bytes] = (),  # type: ignore[assignment]
    css_store: Any | None = None,
    css_config: Any | None = None,
    css_store_json: str | bytes | None = None,
    **config_kwargs: Any,
) -> Model:
    cfg = _merge_config(FitConfig, config, config_kwargs)
    return _eidos_py.fit_html(
        list(html_docs),
        config=cfg,
        context=context,
        css_buffers=list(css_buffers),
        **_css_kwargs(css_store, css_config, css_store_json),
    )


def fit_trees(
    docs: list[Document],
    config: FitConfig | None = None,
    *,
    context: Context | None = None,
    css_buffers: list[str | bytes] = (),  # type: ignore[assignment]
    css_store: Any | None = None,
    css_config: Any | None = None,
    css_store_json: str | bytes | None = None,
    **config_kwargs: Any,
) -> Model:
    cfg = _merge_config(FitConfig, config, config_kwargs)
    return _eidos_py.fit_trees(
        list(docs),
        config=cfg,
        context=context,
        css_buffers=list(css_buffers),
        **_css_kwargs(css_store, css_config, css_store_json),
    )


def distill_html(
    html: str | bytes,
    config: DistillConfig | None = None,
    *,
    context: Context | None = None,
    css_buffers: list[str | bytes] = (),  # type: ignore[assignment]
    css_store: Any | None = None,
    css_config: Any | None = None,
    css_store_json: str | bytes | None = None,
    **config_kwargs: Any,
) -> str:
    cfg = _merge_config(DistillConfig, config, config_kwargs)
    return _eidos_py.distill_html(
        html,
        config=cfg,
        context=context,
        css_buffers=list(css_buffers),
        **_css_kwargs(css_store, css_config, css_store_json),
    )


def distill_tree(
    doc: Document,
    config: DistillConfig | None = None,
    *,
    context: Context | None = None,
    css_buffers: list[str | bytes] = (),  # type: ignore[assignment]
    css_store: Any | None = None,
    css_config: Any | None = None,
    css_store_json: str | bytes | None = None,
    **config_kwargs: Any,
) -> str:
    cfg = _merge_config(DistillConfig, config, config_kwargs)
    return _eidos_py.distill_tree(
        doc,
        config=cfg,
        context=context,
        css_buffers=list(css_buffers),
        **_css_kwargs(css_store, css_config, css_store_json),
    )


def load_rules(rules: dict[str, Any] | str | bytes) -> Model:
    payload = json.dumps(rules) if isinstance(rules, dict) else rules
    return load_rules_json(payload)


def css_analyze(
    css_buffers: list[str | bytes],
    html_docs: list[str | bytes] = (),  # type: ignore[assignment]
    reference_store: Any | None = None,
    config: Any | None = None,
    **config_kwargs: Any,
) -> Any:
    if not has_css_signatures() or _raw_css_analyze is None:
        raise RuntimeError("CSS signatures require Lexbor backend")
    cfg = _merge_config(CssConfig, config, config_kwargs)
    return _raw_css_analyze(
        list(css_buffers),
        html_docs=list(html_docs),
        reference_store=reference_store,
        config=cfg,
    )


def _model_extract_html(
    self: Model,
    html: str | bytes,
    *,
    css_buffers: list[str | bytes] = (),  # type: ignore[assignment]
    css_store: Any | None = None,
    css_config: Any | None = None,
    css_store_json: str | bytes | None = None,
) -> list[dict[str, Any]]:
    raw = self.extract_html_json(
        html,
        css_buffers=list(css_buffers),
        **_css_kwargs(css_store, css_config, css_store_json),
    )
    return json.loads(raw)


def _model_extract_tree(
    self: Model,
    doc: Document,
    *,
    css_buffers: list[str | bytes] = (),  # type: ignore[assignment]
    css_store: Any | None = None,
    css_config: Any | None = None,
    css_store_json: str | bytes | None = None,
) -> list[dict[str, Any]]:
    raw = self.extract_tree_json(
        doc,
        css_buffers=list(css_buffers),
        **_css_kwargs(css_store, css_config, css_store_json),
    )
    return json.loads(raw)


def _model_extract_html_diagnostics(
    self: Model,
    html: str | bytes,
    diag_config: DiagConfig | None = None,
    *,
    css_buffers: list[str | bytes] = (),  # type: ignore[assignment]
    css_store: Any | None = None,
    css_config: Any | None = None,
    css_store_json: str | bytes | None = None,
    **diag_kwargs: Any,
) -> dict[str, Any]:
    dcfg = _merge_config(DiagConfig, diag_config, diag_kwargs)
    raw = self.extract_html_with_diagnostics(
        html,
        diag_config=dcfg,
        css_buffers=list(css_buffers),
        **_css_kwargs(css_store, css_config, css_store_json),
    )
    return json.loads(raw)


def _model_extract_tree_diagnostics(
    self: Model,
    doc: Document,
    diag_config: DiagConfig | None = None,
    *,
    css_buffers: list[str | bytes] = (),  # type: ignore[assignment]
    css_store: Any | None = None,
    css_config: Any | None = None,
    css_store_json: str | bytes | None = None,
    **diag_kwargs: Any,
) -> dict[str, Any]:
    dcfg = _merge_config(DiagConfig, diag_config, diag_kwargs)
    raw = self.extract_tree_with_diagnostics(
        doc,
        diag_config=dcfg,
        css_buffers=list(css_buffers),
        **_css_kwargs(css_store, css_config, css_store_json),
    )
    return json.loads(raw)


def _model_bind_slots_dict(self: Model, mapping: dict[str, Any]) -> Model:
    return self.bind_slots(json.dumps(mapping))


def _model_save_rules(self: Model) -> dict[str, Any]:
    return json.loads(self.save_rules_json())


Model.extract_html = _model_extract_html  # type: ignore[attr-defined]
Model.extract_tree = _model_extract_tree  # type: ignore[attr-defined]
Model.extract_html_diagnostics = _model_extract_html_diagnostics  # type: ignore[attr-defined]
Model.extract_tree_diagnostics = _model_extract_tree_diagnostics  # type: ignore[attr-defined]
Model.bind_slots_dict = _model_bind_slots_dict  # type: ignore[attr-defined]
Model.save_rules = _model_save_rules  # type: ignore[attr-defined]
Model.export_xsel2 = Model.export_xsel2_spec  # type: ignore[attr-defined]

if CssStore is not None:
    CssStore.export_dict = lambda self: json.loads(self.export_json())  # type: ignore[attr-defined]
    CssStore.match = (  # type: ignore[attr-defined]
        lambda self, reference, min_prop_jaccard=0.75, max_simhash_hamming=14: json.loads(
            self.match_json(reference, min_prop_jaccard, max_simhash_hamming)
        )
    )

__all__ = [
    "Context",
    "CssConfig",
    "CssStore",
    "DiagConfig",
    "DistillConfig",
    "DistillFormat",
    "Document",
    "FitConfig",
    "FitMode",
    "Model",
    "SchemaFormat",
    "TemplateDialect",
    "__version__",
    "available_languages",
    "available_toolkits",
    "css_analyze",
    "distill_html",
    "distill_tree",
    "fit_html",
    "fit_trees",
    "has_css_signatures",
    "load_rules",
    "load_rules_json",
]
