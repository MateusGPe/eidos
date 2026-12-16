import concurrent.futures
import gc
import json
import threading
import pytest

import eidos


LIST_HTML_1 = """
<html><body>
  <ul class="products">
    <li class="item"><span class="name">Widget A</span><span class="price">$10.00</span></li>
    <li class="item"><span class="name">Widget B</span><span class="price">$20.00</span></li>
    <li class="item"><span class="name">Widget C</span><span class="price">$30.00</span></li>
  </ul>
</body></html>
"""

LIST_HTML_2 = """
<html><body>
  <ul class="products">
    <li class="item"><span class="name">Gadget X</span><span class="price">$15.00</span></li>
    <li class="item"><span class="name">Gadget Y</span><span class="price">$25.00</span></li>
    <li class="item"><span class="name">Gadget Z</span><span class="price">$35.00</span></li>
  </ul>
</body></html>
"""


def test_raii_context_managers_and_close():
    with eidos.Context() as ctx:
        assert not ctx.is_closed
        ctx.set_float("min_slot_entropy", 0.05)
        saved = json.loads(ctx.save_json())
        assert isinstance(saved, dict)
    assert ctx.is_closed
    with pytest.raises(ValueError, match="closed"):
        ctx.save_json()

    # Global context wrapper close must not destroy the global singleton
    g1 = eidos.Context.global_context()
    g1.close()
    assert g1.is_closed
    g2 = eidos.Context.global_context()
    assert not g2.is_closed
    assert isinstance(json.loads(g2.save_json()), dict)

    with eidos.Document.parse(LIST_HTML_1) as doc:
        assert not doc.is_closed
    assert doc.is_closed

    with eidos.fit_html([LIST_HTML_1, LIST_HTML_2]) as model:
        assert not model.is_closed
        res = model.extract_html(LIST_HTML_1)
        assert len(res["records"]) == 3
    assert model.is_closed
    with pytest.raises(ValueError, match="closed"):
        model.extract_html(LIST_HTML_1)
    with pytest.raises(ValueError, match="closed"):
        model.extract_tree(doc)


def test_fit_config_and_extraction_roundtrip():
    cfg = eidos.FitConfig(
        similarity_threshold=0.65,
        fit_mode=eidos.FitMode.LIST,
        top_k_regions=1,
        keep_all_attrs=False,
    )
    with eidos.fit_html([LIST_HTML_1, LIST_HTML_2], config=cfg) as model:
        res = model.extract_html(LIST_HTML_1)
        assert len(res["records"]) == 3
        raw_json = model.extract_html_json(LIST_HTML_1.encode("utf-8"))
        assert json.loads(raw_json) == res

        diag = model.extract_html_diagnostics(LIST_HTML_1, min_record_count=2)
        assert "records" in diag
        assert "diagnostics" in diag
        assert len(diag["records"]) == 3

        rules = model.save_rules()
        assert isinstance(rules, dict)
        with eidos.load_rules(rules) as reloaded:
            assert reloaded.extract_html(LIST_HTML_2) == model.extract_html(LIST_HTML_2)

        jinja_tpl = model.emit_template(eidos.TemplateDialect.JINJA2)
        mustache_tpl = model.emit_template(eidos.TemplateDialect.MUSTACHE)
        assert "{{" in jinja_tpl
        assert "{{" in mustache_tpl

        xsel2 = model.export_xsel2()
        assert isinstance(xsel2, str)
        assert "Scraper()" in xsel2


def test_labeled_seeds_and_bind_slots():
    with eidos.fit_html(
        [LIST_HTML_1],
        labeled_seeds={"title": ["Widget A", "Widget B"], "cost": ["$10.00", "$20.00"]},
    ) as model:
        records = model.extract_html(LIST_HTML_1)["records"]
        assert len(records) == 3
        first_keys = set(records[0].keys())
        assert "title" in first_keys or "cost" in first_keys

        # Rename an existing slot via bind_slots_dict
        slot_to_rename = next(iter(first_keys))
        with model.bind_slots_dict({"rename": {slot_to_rename: "renamed_field"}}) as bound:
            bound_records = bound.extract_html(LIST_HTML_1)["records"]
            assert "renamed_field" in bound_records[0]


def test_document_trees_and_distill():
    with eidos.Document.parse(LIST_HTML_1) as d1, eidos.Document.parse(LIST_HTML_2.encode("utf-8")) as d2:
        with eidos.fit_trees([d1, d2], fit_mode=eidos.FitMode.LIST) as model:
            tree_res = model.extract_tree(d1)
            assert len(tree_res["records"]) == 3
            diag = model.extract_tree_diagnostics(d2)
            assert len(diag["records"]) == 3

        distilled_html = eidos.distill_tree(d1, format=eidos.DistillFormat.HTML)
        assert "<li" in distilled_html or "Widget" in distilled_html

    distilled_json = eidos.distill_html(LIST_HTML_1, format=eidos.DistillFormat.JSON)
    parsed = json.loads(distilled_json)
    assert isinstance(parsed, (dict, list))


def test_css_store_raii_and_pipeline():
    if not eidos.has_css_signatures():
        pytest.skip("Built without Lexbor CSS signatures")

    css = ".a1b2c3 { color: red; font-weight: bold; } .x9y8z7 { font-size: 12px; }"
    html = '<html><body><ul class="p"><li class="a1b2c3">One</li><li class="a1b2c3">Two</li></ul></body></html>'

    with eidos.css_analyze([css], [html], min_prop_jaccard=0.75) as store:
        assert not store.is_closed
        exported = store.export_dict()
        assert isinstance(exported, dict)
        with eidos.CssStore.import_json(store.export_json()) as reimported:
            matches = store.match(reimported)
            assert isinstance(matches, dict)
        with eidos.fit_html([html], css_buffers=[css], css_store=store, enable_css_canonicalization=True) as model:
            res = model.extract_html(html, css_buffers=[css], css_store=store)
            assert len(res["records"]) >= 1
    assert store.is_closed
    with pytest.raises(ValueError, match="closed"):
        store.export_json()


def test_error_handling_and_multithreaded_gil_release():
    with pytest.raises(TypeError):
        eidos.FitConfig(nonexistent_flag=True)

    with pytest.raises(TypeError):
        eidos.Document.parse(12345)  # type: ignore[arg-type]

    with pytest.raises(RuntimeError):
        eidos.fit_html([])

    with eidos.fit_html([LIST_HTML_1, LIST_HTML_2]) as model:
        with concurrent.futures.ThreadPoolExecutor(max_workers=4) as pool:
            futures = [pool.submit(model.extract_html, LIST_HTML_1) for _ in range(16)]
            results = [f.result() for f in futures]
        assert all(len(r["records"]) == 3 for r in results)


def test_raii_lifecycle_edge_cases():
    # Double close() is idempotent and exception inside `with` still closes handle
    with pytest.raises(RuntimeError, match="boom"):
        with eidos.Context() as ctx:
            assert not ctx.is_closed
            raise RuntimeError("boom")
    assert ctx.is_closed
    ctx.close()
    ctx.close()
    with pytest.raises(ValueError, match="closed"):
        ctx.set_float("type_inference_min_ratio", 0.75)
    with pytest.raises(ValueError, match="closed"):
        ctx.set_uint("css_min_hash_length", 6)
    with pytest.raises(ValueError, match="closed"):
        ctx.set_list("currency_prefixes", ["$"])
    with pytest.raises(ValueError, match="closed"):
        ctx.add_list_item("currency_prefixes", "EUR")
    with pytest.raises(ValueError, match="closed"):
        ctx.set_map_entry("tag_slot_names", "h1", "heading")
    with pytest.raises(ValueError, match="closed"):
        ctx.load_json("{}")
    with pytest.raises(ValueError, match="closed"):
        ctx.reset()

    with pytest.raises(RuntimeError, match="boom"):
        with eidos.Document.parse(LIST_HTML_1) as doc:
            assert not doc.is_closed
            raise RuntimeError("boom")
    assert doc.is_closed
    doc.close()
    doc.close()
    with pytest.raises(ValueError, match="closed"):
        eidos.fit_trees([doc])
    with pytest.raises(ValueError, match="closed"):
        eidos.distill_tree(doc)

    with pytest.raises(RuntimeError, match="boom"):
        with eidos.fit_html([LIST_HTML_1, LIST_HTML_2]) as model:
            assert not model.is_closed
            raise RuntimeError("boom")
    assert model.is_closed
    model.close()
    model.close()
    for fn in (
        lambda: model.extract_html(LIST_HTML_1),
        lambda: model.extract_html_json(LIST_HTML_1),
        lambda: model.extract_html_diagnostics(LIST_HTML_1),
        lambda: model.save_rules(),
        lambda: model.emit_template(),
        lambda: model.export_xsel2(),
        lambda: model.bind_slots_dict({"rename": {}}),
    ):
        with pytest.raises(ValueError, match="closed"):
            fn()

    # Global context close isolation across repeated cycles
    for _ in range(5):
        g = eidos.Context.global_context()
        assert not g.is_closed
        g.close()
        assert g.is_closed
    assert not eidos.Context.global_context().is_closed

    # GC cleanup without explicit close()
    for _ in range(25):
        _ = eidos.Document.parse(LIST_HTML_1)
        _ = eidos.Context()
        _ = eidos.fit_html([LIST_HTML_1, LIST_HTML_2])
    gc.collect()

    if eidos.has_css_signatures():
        css = ".a1b2c3 { color: red; }"
        html = '<html><body><ul><li class="a1b2c3">One</li></ul></body></html>'
        with pytest.raises(RuntimeError, match="boom"):
            with eidos.css_analyze([css], [html]) as store:
                raise RuntimeError("boom")
        assert store.is_closed
        store.close()
        with pytest.raises(ValueError, match="closed"):
            store.export_dict()
        with pytest.raises(ValueError, match="closed"):
            eidos.css_analyze([css], [html], reference_store=store)


def test_multithreaded_all_operations_determinism():
    with (
        eidos.Document.parse(LIST_HTML_1) as doc1,
        eidos.fit_html([LIST_HTML_1, LIST_HTML_2], fit_mode=eidos.FitMode.LIST) as model,
    ):
        expected_extract = model.extract_html(LIST_HTML_1)
        expected_tree = model.extract_tree(doc1)
        expected_diag = model.extract_html_diagnostics(LIST_HTML_1)
        expected_rules = model.save_rules()
        expected_tpl = model.emit_template(eidos.TemplateDialect.JINJA2)
        expected_xsel = model.export_xsel2()
        expected_distill = eidos.distill_tree(doc1, format=eidos.DistillFormat.HTML)

        workers = 8
        iters = 32
        barrier = threading.Barrier(workers)

        def worker(_idx: int) -> None:
            barrier.wait(timeout=5.0)
            assert model.extract_html(LIST_HTML_1) == expected_extract
            assert model.extract_tree(doc1) == expected_tree
            assert model.extract_html_diagnostics(LIST_HTML_1) == expected_diag
            assert model.save_rules() == expected_rules
            assert model.emit_template(eidos.TemplateDialect.JINJA2) == expected_tpl
            assert model.export_xsel2() == expected_xsel
            assert eidos.distill_tree(doc1, format=eidos.DistillFormat.HTML) == expected_distill
            with eidos.fit_html([LIST_HTML_1, LIST_HTML_2], fit_mode=eidos.FitMode.LIST) as m2:
                assert m2.save_rules() == expected_rules

        with concurrent.futures.ThreadPoolExecutor(max_workers=workers) as pool:
            futures = [pool.submit(worker, i) for i in range(iters)]
            for f in futures:
                f.result()


def test_multithreaded_context_readers_writers():
    with eidos.Context() as ctx:
        stop = threading.Event()
        errors: list[BaseException] = []

        def writer() -> None:
            try:
                for i in range(40):
                    if i % 2 == 0:
                        assert ctx.set_list("currency_prefixes", ["$", "EUR"])
                        assert ctx.set_float("type_inference_min_ratio", 0.75)
                    else:
                        assert ctx.set_list("currency_prefixes", ["$", "GBP", "CHF"])
                        assert ctx.add_list_item("currency_prefixes", "JPY")
                        assert ctx.set_map_entry("tag_slot_names", "h1", "heading")
                    if i % 15 == 14:
                        assert ctx.load_json('{"type_inference_min_ratio": 0.75}', merge=True)
            except BaseException as exc:  # pragma: no cover
                errors.append(exc)

        def reader() -> None:
            try:
                while not stop.is_set():
                    saved = json.loads(ctx.save_json())
                    assert isinstance(saved, dict)
                    with eidos.fit_html([LIST_HTML_1, LIST_HTML_2], context=ctx) as m:
                        res = m.extract_html(LIST_HTML_1)
                        assert len(res["records"]) == 3
            except BaseException as exc:  # pragma: no cover
                errors.append(exc)

        w_threads = [threading.Thread(target=writer) for _ in range(2)]
        r_threads = [threading.Thread(target=reader) for _ in range(4)]
        for t in w_threads + r_threads:
            t.start()
        for t in w_threads:
            t.join(timeout=15.0)
        stop.set()
        for t in r_threads:
            t.join(timeout=15.0)
        assert not errors


def test_multithreaded_close_vs_inflight_operations():
    # Stress close() racing with concurrent GIL-released calls across Model, Document, Context.
    for _ in range(20):
        model = eidos.fit_html([LIST_HTML_1, LIST_HTML_2], fit_mode=eidos.FitMode.LIST)
        doc = eidos.Document.parse(LIST_HTML_1)
        ctx = eidos.Context()
        workers = 6
        barrier = threading.Barrier(workers + 1)

        def run_worker(kind: int) -> None:
            barrier.wait(timeout=5.0)
            for _ in range(8):
                try:
                    if kind % 3 == 0:
                        res = model.extract_html(LIST_HTML_1)
                        assert len(res["records"]) == 3
                    elif kind % 3 == 1:
                        res = model.extract_tree(doc)
                        assert len(res["records"]) == 3
                    else:
                        saved = json.loads(ctx.save_json())
                        assert isinstance(saved, dict)
                except ValueError as exc:
                    assert "closed" in str(exc)

        with concurrent.futures.ThreadPoolExecutor(max_workers=workers) as pool:
            futures = [pool.submit(run_worker, i) for i in range(workers)]
            barrier.wait(timeout=5.0)
            model.close()
            doc.close()
            ctx.close()
            for f in futures:
                f.result()


def test_pack_discovery_and_context_selection():
    toolkits = eidos.available_toolkits()
    languages = eidos.available_languages()
    assert isinstance(toolkits, list)
    assert isinstance(languages, list)
    assert {"css_frameworks", "css_in_js", "core_web"}.issubset(set(toolkits))
    assert {"en", "pt", "currency_global"}.issubset(set(languages))

    with eidos.Context() as ctx:
        assert ctx.add_list_item("currency_prefixes", "CHF")
        assert ctx.set_list("toolkits", ["core_web"])
        assert ctx.set_list("languages", ["en"])
        saved = json.loads(ctx.save_json())
        assert saved["toolkits"] == ["core_web"]
        assert saved["languages"] == ["en"]
        assert "CHF" in saved["currency_prefixes"]


