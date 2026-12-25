#!/usr/bin/env python3
"""Genere corpus/*.svg + manifest.json (cas, thumb, rc/detail attendus,
comparaison reference Python ou non)."""
import json
import os

HERE = os.path.dirname(os.path.abspath(__file__))
CORPUS = os.path.join(HERE, "corpus")

# (nom, svg, thumb, rc, detail, ref)
CASES = [
    ("rect_basic", '<svg width="100" height="50"><rect x="10" y="10" width="80" height="30" fill="#ff0000"/></svg>', 100, 1, 0, True),
    ("rect_rounded", '<svg viewBox="0 0 100 100"><rect x="10" y="20" width="80" height="60" rx="15" ry="10" fill="steelblue" stroke="navy" stroke-width="3"/></svg>', 100, 1, 0, True),
    ("rect_rx_only", '<svg viewBox="0 0 100 100"><rect x="5" y="5" width="90" height="90" rx="45" fill="orange"/></svg>', 96, 1, 0, True),
    ("circle", '<svg width="100" height="100"><circle cx="50" cy="50" r="40" fill="blue"/></svg>', 100, 1, 0, True),
    ("ellipse_stroke", '<svg viewBox="0 0 120 80"><ellipse cx="60" cy="40" rx="50" ry="25" fill="none" stroke="crimson" stroke-width="6"/></svg>', 120, 1, 0, True),
    ("line_caps", '<svg viewBox="0 0 100 100"><line x1="10" y1="20" x2="90" y2="20" stroke="black" stroke-width="12" stroke-linecap="butt"/><line x1="10" y1="50" x2="90" y2="50" stroke="red" stroke-width="12" stroke-linecap="round"/><line x1="10" y1="80" x2="90" y2="80" stroke="green" stroke-width="12" stroke-linecap="square"/></svg>', 100, 1, 0, True),
    ("polyline_joins", '<svg viewBox="0 0 100 100"><polyline points="10,90 50,10 90,90" fill="none" stroke="red" stroke-width="14" stroke-linejoin="miter"/><polyline points="10,60 50,30 90,60" fill="none" stroke="blue" stroke-width="10" stroke-linejoin="bevel"/></svg>', 100, 1, 0, True),
    ("polyline_round", '<svg viewBox="0 0 100 100"><polyline points="10,90 50,10 90,90" fill="none" stroke="purple" stroke-width="16" stroke-linejoin="round" stroke-linecap="round"/></svg>', 100, 1, 0, True),
    ("polygon_star", '<svg viewBox="0 0 100 100"><polygon points="50,5 61,40 98,40 68,62 79,95 50,73 21,95 32,62 2,40 39,40" fill="gold" stroke="darkgoldenrod" stroke-width="2"/></svg>', 100, 1, 0, True),
    ("path_cubic", '<svg viewBox="0 0 100 100"><path d="M10 90 C30 10 70 10 90 90 L50 50 Z" fill="green" stroke="black" stroke-width="3"/></svg>', 100, 1, 0, True),
    ("path_smooth", '<svg viewBox="0 0 100 100"><path d="M5 50 C25 5 45 5 50 50 S75 95 95 50" fill="none" stroke="teal" stroke-width="5"/></svg>', 100, 1, 0, True),
    ("path_quad", '<svg viewBox="0 0 100 100"><path d="M5 80 Q50 5 95 80 T5 80" fill="salmon" stroke="maroon" stroke-width="2"/></svg>', 100, 1, 0, True),
    ("path_arc", '<svg viewBox="0 0 100 100"><path d="M10 50 A40 40 0 1 1 90 50 A40 40 0 1 1 10 50" fill="orange"/></svg>', 100, 1, 0, True),
    ("path_arc_ellipse_rot", '<svg viewBox="0 0 100 100"><path d="M15 50 A35 18 30 1 0 85 50 A35 18 30 1 0 15 50 Z" fill="violet" stroke="indigo" stroke-width="2"/></svg>', 100, 1, 0, True),
    ("path_arc_flags_packed", '<svg viewBox="0 0 100 100"><path d="M20 50a30 30 0 0150 20" fill="none" stroke="black" stroke-width="4"/></svg>', 100, 1, 0, True),
    ("path_relative_implicit", '<svg viewBox="0 0 100 100"><path d="m10 10 80 0 0 80 -80 0 z m20 20 h40 v40 h-40 z" fill="navy" fill-rule="evenodd"/></svg>', 100, 1, 0, True),
    ("path_hv", '<svg viewBox="0 0 100 100"><path d="M10 10 H90 V90 H10 Z" fill="olive"/></svg>', 80, 1, 0, True),
    ("path_multi_sub", '<svg viewBox="0 0 100 100"><path d="M10 10 h30 v30 h-30 z M60 60 h30 v30 h-30 z" fill="firebrick"/></svg>', 100, 1, 0, True),
    ("fill_rule_nonzero", '<svg viewBox="0 0 100 100"><path d="M10 10 H90 V90 H10 Z M30 30 H70 V70 H30 Z" fill="black"/></svg>', 100, 1, 0, True),
    ("fill_rule_evenodd", '<svg viewBox="0 0 100 100"><path d="M10 10 H90 V90 H10 Z M30 30 H70 V70 H30 Z" fill="black" fill-rule="evenodd"/></svg>', 100, 1, 0, True),
    ("transforms", '<svg viewBox="0 0 100 100"><g transform="translate(50 50) rotate(45)"><rect x="-30" y="-30" width="60" height="60" fill="red"/></g><rect x="5" y="5" width="20" height="20" fill="blue" transform="skewX(20)"/><circle cx="20" cy="80" r="12" fill="green" transform="scale(1.5 0.7)"/></svg>', 100, 1, 0, True),
    ("transform_matrix", '<svg viewBox="0 0 100 100"><rect x="0" y="0" width="50" height="50" fill="purple" transform="matrix(0.8 0.6 -0.6 0.8 50 0)"/></svg>', 100, 1, 0, True),
    ("transform_rotate_center", '<svg viewBox="0 0 100 100"><rect x="40" y="10" width="20" height="80" fill="teal" transform="rotate(30 50 50)"/></svg>', 100, 1, 0, True),
    ("nested_g_inherit", '<svg viewBox="0 0 100 100"><g fill="red" stroke="black" stroke-width="2" opacity="0.8"><g fill="blue"><rect x="10" y="10" width="40" height="40"/><circle cx="70" cy="70" r="20" fill="green"/></g></g></svg>', 100, 1, 0, True),
    ("style_override", '<svg viewBox="0 0 100 100"><rect width="100" height="100" fill="red" style="fill:rgb(0,128,255);opacity:0.5"/><rect x="20" y="20" width="60" height="60" style="fill:#00ff00 !important;stroke:black;stroke-width:4"/></svg>', 100, 1, 0, True),
    ("colors", '<svg viewBox="0 0 100 100"><rect x="0" y="0" width="25" height="100" fill="#f00"/><rect x="25" y="0" width="25" height="100" fill="#00ff0080"/><rect x="50" y="0" width="25" height="100" fill="rgb(0,0,255)"/><rect x="75" y="0" width="25" height="100" fill="rgba(255,255,0,0.5)"/></svg>', 100, 1, 0, True),
    ("colors2", '<svg viewBox="0 0 100 100"><rect x="0" y="0" width="34" height="100" fill="hsl(120,100%,25%)"/><rect x="34" y="0" width="33" height="100" fill="rgb(100% 0% 50% / 80%)"/><rect x="67" y="0" width="33" height="100" fill="rebeccapurple"/></svg>', 99, 1, 0, True),
    ("current_color", '<svg viewBox="0 0 100 100" color="#123456"><rect x="10" y="10" width="80" height="80" fill="currentColor"/><g color="orange"><circle cx="50" cy="50" r="25" fill="currentColor"/></g></svg>', 100, 1, 0, True),
    ("opacity_overlap", '<svg viewBox="0 0 100 100"><rect x="10" y="10" width="60" height="60" fill="red" fill-opacity="0.6"/><rect x="30" y="30" width="60" height="60" fill="blue" opacity="0.6"/></svg>', 100, 1, 0, True),
    ("stroke_opacity", '<svg viewBox="0 0 100 100"><rect x="15" y="15" width="70" height="70" fill="yellow" stroke="black" stroke-width="14" stroke-opacity="0.4"/></svg>', 100, 1, 0, True),
    ("viewbox_meet", '<svg width="100" height="100" viewBox="0 0 200 100"><rect width="200" height="100" fill="red"/></svg>', 100, 1, 0, True),
    ("viewbox_slice", '<svg width="100" height="100" viewBox="0 0 200 100" preserveAspectRatio="xMidYMid slice"><rect width="200" height="100" fill="red"/><circle cx="100" cy="50" r="30" fill="blue"/></svg>', 100, 1, 0, True),
    ("viewbox_none", '<svg width="100" height="60" viewBox="0 0 50 50" preserveAspectRatio="none"><circle cx="25" cy="25" r="25" fill="green"/></svg>', 100, 1, 0, True),
    ("viewbox_align", '<svg width="100" height="100" viewBox="0 0 200 100" preserveAspectRatio="xMaxYMin meet"><rect width="200" height="100" fill="red"/></svg>', 100, 1, 0, True),
    ("viewbox_offset", '<svg viewBox="-50 -50 100 100"><circle cx="0" cy="0" r="40" fill="purple"/></svg>', 100, 1, 0, True),
    ("units", '<svg width="25.4mm" height="1in"><rect width="72pt" height="6pc" fill="navy"/></svg>', 96, 1, 0, True),
    ("percent_geom", '<svg viewBox="0 0 200 100"><rect x="10%" y="10%" width="80%" height="80%" fill="teal"/></svg>', 100, 1, 0, True),
    ("no_dims", '<svg><rect width="300" height="150" fill="gray"/></svg>', 120, 1, 0, True),
    ("width_only_vb", '<svg width="80" viewBox="0 0 40 20"><rect width="40" height="20" fill="maroon"/></svg>', 80, 1, 0, True),
    ("use_internal", '<svg viewBox="0 0 100 100"><defs><rect id="r" x="0" y="0" width="40" height="40" fill="purple"/></defs><use href="#r" x="10" y="10"/><use href="#r" x="50" y="50" opacity="0.5"/></svg>', 100, 1, 0, True),
    ("use_group_inherit", '<svg viewBox="0 0 100 100"><defs><g id="g"><circle cx="0" cy="0" r="18"/></g></defs><use href="#g" x="30" y="50" fill="red"/><use href="#g" x="70" y="50" fill="blue"/></svg>', 100, 1, 0, True),
    ("symbol_use", '<svg viewBox="0 0 100 100"><defs><symbol id="s" viewBox="0 0 10 10"><rect width="10" height="10" fill="teal"/><circle cx="5" cy="5" r="3" fill="white"/></symbol></defs><use href="#s" x="20" y="20" width="60" height="60"/></svg>', 100, 1, 0, True),
    ("nested_svg", '<svg viewBox="0 0 100 100"><svg x="25" y="25" width="50" height="50" viewBox="0 0 10 10"><rect width="10" height="10" fill="navy"/></svg></svg>', 100, 1, 0, True),
    ("display_visibility", '<svg viewBox="0 0 100 100"><rect width="100" height="100" fill="red" display="none"/><rect width="60" height="60" fill="green" visibility="hidden"/><rect x="20" y="20" width="60" height="60" fill="blue"/></svg>', 100, 1, 0, True),
    ("paint_order", '<svg viewBox="0 0 100 100"><circle cx="50" cy="50" r="35" fill="yellow" stroke="black" stroke-width="20" paint-order="stroke"/></svg>', 100, 1, 0, True),
    ("miter_limit", '<svg viewBox="0 0 100 100"><polyline points="10,50 50,55 90,50" fill="none" stroke="black" stroke-width="10" stroke-miterlimit="1"/></svg>', 100, 1, 0, True),
    ("closed_stroke", '<svg viewBox="0 0 100 100"><polygon points="50,10 90,90 10,90" fill="none" stroke="darkgreen" stroke-width="12"/></svg>', 100, 1, 0, True),
    ("zero_length_round", '<svg viewBox="0 0 100 100"><path d="M50 50 H50" stroke="red" stroke-width="20" stroke-linecap="round" fill="none"/></svg>', 100, 1, 0, True),
    ("xml_misc", '<?xml version="1.0" encoding="UTF-8"?>\n<!-- commentaire -->\n<!DOCTYPE svg PUBLIC "-//W3C//DTD SVG 1.1//EN" "http://example.invalid/svg.dtd">\n<svg xmlns="http://www.w3.org/2000/svg" xmlns:xlink="http://www.w3.org/1999/xlink" viewBox="0 0 100 100"><title>Titre &amp; test</title><desc>desc</desc><rect width="100" height="100" fill="olive"/></svg>', 64, 1, 0, True),
    ("namespace_prefix", '<svg:svg xmlns:svg="http://www.w3.org/2000/svg" viewBox="0 0 100 100"><svg:rect width="100" height="100" fill="brown"/></svg:svg>', 64, 1, 0, False),
    ("single_quotes", "<svg viewBox='0 0 100 100'><rect width='100' height='100' fill='pink'/></svg>", 64, 1, 0, True),
    ("unknown_element", '<svg viewBox="0 0 100 100"><sodipodi:namedview xmlns:sodipodi="http://example.invalid" id="nv"/><rect width="100" height="100" fill="gold"/></svg>', 64, 1, 0, False),
    ("empty_svg", '<svg viewBox="0 0 100 100"></svg>', 64, 1, 0, True),
    ("selfclose_root", '<svg width="40" height="20"/>', 64, 1, 0, True),
    ("tiny_upscale", '<svg width="4" height="2"><rect width="4" height="2" fill="red"/></svg>', 256, 1, 0, True),
    ("wide_ratio", '<svg viewBox="0 0 400 10"><rect width="400" height="10" fill="blue"/></svg>', 200, 1, 0, True),
    ("icon_like", '<svg viewBox="0 0 24 24" fill="none" stroke="#333" stroke-width="2" stroke-linecap="round" stroke-linejoin="round"><path d="M3 12a9 9 0 1 0 18 0a9 9 0 1 0-18 0"/><path d="M12 7v5l3 3"/></svg>', 96, 1, 0, True),
    ("url_fallback", '<svg viewBox="0 0 100 100"><rect width="100" height="100" fill="url(#missing) red"/></svg>', 64, 1, 0, True),
    ("feather_like", '<svg xmlns="http://www.w3.org/2000/svg" width="24" height="24" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2" stroke-linecap="round" stroke-linejoin="round"><path d="M20.84 4.61a5.5 5.5 0 0 0-7.78 0L12 5.67l-1.06-1.06a5.5 5.5 0 0 0-7.78 7.78l1.06 1.06L12 21.23l7.78-7.78 1.06-1.06a5.5 5.5 0 0 0 0-7.78z"/></svg>', 96, 1, 0, True),
    ("inkscape_like", '<?xml version="1.0"?><svg xmlns="http://www.w3.org/2000/svg" xmlns:sodipodi="http://sodipodi.sourceforge.net/DTD/sodipodi-0.dtd" xmlns:inkscape="http://www.inkscape.org/namespaces/inkscape" width="100mm" height="100mm" viewBox="0 0 100 100"><sodipodi:namedview id="nv"/><defs id="defs1"><linearGradient id="g1"><stop offset="0" stop-color="#ff0000"/></linearGradient></defs><metadata><rdf>RDF</rdf></metadata><g inkscape:label="layer1"><rect x="10" y="10" width="80" height="80" style="fill:#3366cc;stroke:#000000;stroke-width:2"/></g></svg>', 100, 1, 0, False),
    ("packed_numbers", '<svg viewBox="0 0 100 100"><path d="M10-20L90 10.5.5 90z" fill="red" transform="translate(0 20)"/></svg>', 100, 1, 0, True),
    ("xlink_use", '<svg xmlns:xlink="http://www.w3.org/1999/xlink" viewBox="0 0 100 100"><defs><circle id="c" cx="0" cy="0" r="30" fill="orange"/></defs><use xlink:href="#c" x="50" y="50"/></svg>', 100, 1, 0, False),
    ("scientific", '<svg viewBox="0 0 1e2 1.0e2"><rect x="1e1" y="1e1" width="8e1" height="8e1" fill="blue"/></svg>', 100, 1, 0, True),
    # non supportes / erreurs
    ("text_basic", '<svg width="100" height="100"><text x="10" y="50" font-size="20">hi</text></svg>', 100, 1, 0, False),
    ("text_anchor", '<svg viewBox="0 0 200 60"><text x="100" y="25" font-size="16" text-anchor="middle">centre</text><text x="200" y="50" font-size="16" text-anchor="end">fin</text></svg>', 200, 1, 0, False),
    ("text_style", '<svg viewBox="0 0 200 80"><text x="10" y="30" style="font-size:20px;font-weight:bold;fill:#c00000">Gras</text><text x="10" y="65" font-size="20" font-style="italic">italique</text></svg>', 200, 1, 0, False),
    ("text_tspan", '<svg viewBox="0 0 200 80"><text font-size="16"><tspan x="10" y="30">un</tspan><tspan x="10" y="60" fill="blue">deux</tspan></text></svg>', 200, 1, 0, False),
    ("text_entities", '<svg viewBox="0 0 200 60"><text x="10" y="40" font-size="18">caf&eacute; &amp; th&#233; &#x20AC;</text></svg>', 200, 1, 0, False),
    ("text_utf8", '<svg viewBox="0 0 200 60"><text x="10" y="40" font-size="18">été à Noël</text></svg>', 200, 1, 0, False),
    ("text_dxdy_rotate", '<svg viewBox="0 0 100 100"><text x="20" y="80" font-size="16" rotate="-45">diag</text><text x="10" y="20" dx="30" dy="10" font-size="14">dxdy</text></svg>', 100, 1, 0, False),
    ("textpath_unsupported", '<svg viewBox="0 0 100 100"><defs><path id="p" d="M10 50 H90"/></defs><text><textPath href="#p">abc</textPath></text></svg>', 64, 4, 4, False),
    ("image_unsupported", '<svg width="100" height="100"><image href="x.png" width="100" height="100"/></svg>', 64, 4, 7, False),
    # images embarquees data: URI (verifiees vs librsvg)
    ("image_png", '<svg viewBox="0 0 100 100"><image x="10" y="10" width="80" height="80" href="data:image/png;base64,iVBORw0KGgoAAAANSUhEUgAAACAAAAAgCAYAAABzenr0AAAAMklEQVR4nO3OsQkAIBDAwAgWP7ab6xg2F0h/q86d6te76WsAAAAAAAAAAAAAAAAAAAAPUvkD7WyPq0MAAAAASUVORK5CYII="/></svg>', 100, 1, 0, False),
    ("image_png_downscale", '<svg viewBox="0 0 100 100"><image width="100" height="100" href="data:image/png;base64,iVBORw0KGgoAAAANSUhEUgAAACAAAAAgCAYAAABzenr0AAAAMklEQVR4nO3OsQkAIBDAwAgWP7ab6xg2F0h/q86d6te76WsAAAAAAAAAAAAAAAAAAAAPUvkD7WyPq0MAAAAASUVORK5CYII="/></svg>', 32, 1, 0, False),
    ("image_png_par_meet", '<svg viewBox="0 0 100 100"><rect width="100" height="100" fill="#ffffff"/><image width="100" height="50" href="data:image/png;base64,iVBORw0KGgoAAAANSUhEUgAAACAAAAAgCAYAAABzenr0AAAAMklEQVR4nO3OsQkAIBDAwAgWP7ab6xg2F0h/q86d6te76WsAAAAAAAAAAAAAAAAAAAAPUvkD7WyPq0MAAAAASUVORK5CYII="/></svg>', 100, 1, 0, False),
    ("image_png_par_none", '<svg viewBox="0 0 100 100"><image width="100" height="50" preserveAspectRatio="none" href="data:image/png;base64,iVBORw0KGgoAAAANSUhEUgAAACAAAAAgCAYAAABzenr0AAAAMklEQVR4nO3OsQkAIBDAwAgWP7ab6xg2F0h/q86d6te76WsAAAAAAAAAAAAAAAAAAAAPUvkD7WyPq0MAAAAASUVORK5CYII="/></svg>', 100, 1, 0, False),
    ("image_png_par_slice", '<svg viewBox="0 0 100 100"><image width="100" height="50" preserveAspectRatio="xMidYMid slice" href="data:image/png;base64,iVBORw0KGgoAAAANSUhEUgAAACAAAAAgCAYAAABzenr0AAAAMklEQVR4nO3OsQkAIBDAwAgWP7ab6xg2F0h/q86d6te76WsAAAAAAAAAAAAAAAAAAAAPUvkD7WyPq0MAAAAASUVORK5CYII="/></svg>', 100, 1, 0, False),
    ("image_png_alpha_opacity", '<svg viewBox="0 0 100 100"><rect width="100" height="100" fill="#00ff00"/><image width="100" height="100" opacity="0.7" href="data:image/png;base64,iVBORw0KGgoAAAANSUhEUgAAABAAAAAQCAYAAAAf8/9hAAAAI0lEQVR4nGNkSGEIEGBg4CAXszAwCDBQAkYNGDVg1IDBYgAAxy4DSntLoPUAAAAASUVORK5CYII="/></svg>', 100, 1, 0, False),
    ("image_png_transform_clip", '<svg viewBox="0 0 100 100"><defs><clipPath id="c"><circle cx="50" cy="50" r="40"/></clipPath></defs><g clip-path="url(#c)"><image width="100" height="100" transform="rotate(30 50 50)" href="data:image/png;base64,iVBORw0KGgoAAAANSUhEUgAAACAAAAAgCAYAAABzenr0AAAAMklEQVR4nO3OsQkAIBDAwAgWP7ab6xg2F0h/q86d6te76WsAAAAAAAAAAAAAAAAAAAAPUvkD7WyPq0MAAAAASUVORK5CYII="/></g></svg>', 100, 1, 0, False),
    ("image_png_repeat", '<svg viewBox="0 0 100 100"><image width="50" height="50" href="data:image/png;base64,iVBORw0KGgoAAAANSUhEUgAAACAAAAAgCAYAAABzenr0AAAAMklEQVR4nO3OsQkAIBDAwAgWP7ab6xg2F0h/q86d6te76WsAAAAAAAAAAAAAAAAAAAAPUvkD7WyPq0MAAAAASUVORK5CYII="/><image x="50" y="50" width="50" height="50" href="data:image/png;base64,iVBORw0KGgoAAAANSUhEUgAAACAAAAAgCAYAAABzenr0AAAAMklEQVR4nO3OsQkAIBDAwAgWP7ab6xg2F0h/q86d6te76WsAAAAAAAAAAAAAAAAAAAAPUvkD7WyPq0MAAAAASUVORK5CYII="/></svg>', 100, 1, 0, False),
    ("image_no_wh", '<svg width="100" height="100"><image href="data:image/png;base64,iVBORw0KGgoAAAANSUhEUgAAACAAAAAgCAYAAABzenr0AAAAMklEQVR4nO3OsQkAIBDAwAgWP7ab6xg2F0h/q86d6te76WsAAAAAAAAAAAAAAAAAAAAPUvkD7WyPq0MAAAAASUVORK5CYII="/></svg>', 100, 1, 0, False),
    ("image_w_only", '<svg width="100" height="100"><image width="100" href="data:image/png;base64,iVBORw0KGgoAAAANSUhEUgAAACAAAAAgCAYAAABzenr0AAAAMklEQVR4nO3OsQkAIBDAwAgWP7ab6xg2F0h/q86d6te76WsAAAAAAAAAAAAAAAAAAAAPUvkD7WyPq0MAAAAASUVORK5CYII="/></svg>', 100, 1, 0, False),
    ("image_jpeg", '<svg viewBox="0 0 100 100"><image width="100" height="100" href="data:image/jpeg;base64,/9j/4AAQSkZJRgABAQAAAQABAAD/2wBDAAMCAgMCAgMDAwMEAwMEBQgFBQQEBQoHBwYIDAoMDAsKCwsNDhIQDQ4RDgsLEBYQERMUFRUVDA8XGBYUGBIUFRT/2wBDAQMEBAUEBQkFBQkUDQsNFBQUFBQUFBQUFBQUFBQUFBQUFBQUFBQUFBQUFBQUFBQUFBQUFBQUFBQUFBQUFBQUFBT/wAARCAAQABADASIAAhEBAxEB/8QAHwAAAQUBAQEBAQEAAAAAAAAAAAECAwQFBgcICQoL/8QAtRAAAgEDAwIEAwUFBAQAAAF9AQIDAAQRBRIhMUEGE1FhByJxFDKBkaEII0KxwRVS0fAkM2JyggkKFhcYGRolJicoKSo0NTY3ODk6Q0RFRkdISUpTVFVWV1hZWmNkZWZnaGlqc3R1dnd4eXqDhIWGh4iJipKTlJWWl5iZmqKjpKWmp6ipqrKztLW2t7i5usLDxMXGx8jJytLT1NXW19jZ2uHi4+Tl5ufo6erx8vP09fb3+Pn6/8QAHwEAAwEBAQEBAQEBAQAAAAAAAAECAwQFBgcICQoL/8QAtREAAgECBAQDBAcFBAQAAQJ3AAECAxEEBSExBhJBUQdhcRMiMoEIFEKRobHBCSMzUvAVYnLRChYkNOEl8RcYGRomJygpKjU2Nzg5OkNERUZHSElKU1RVVldYWVpjZGVmZ2hpanN0dXZ3eHl6goOEhYaHiImKkpOUlZaXmJmaoqOkpaanqKmqsrO0tba3uLm6wsPExcbHyMnK0tPU1dbX2Nna4uPk5ebn6Onq8vP09fb3+Pn6/9oADAMBAAIRAxEAPwD5K8J/Cr7n7n9K9m8J/Cr7n7n9K9j8KfCn7n7n9K9l8J/Cn7n7n9K8XOeMN/eNPDbj34PfP//Z"/></svg>', 100, 1, 0, False),
    ("image_gif", '<svg viewBox="0 0 100 100"><image width="100" height="100" href="data:image/gif;base64,R0lGODdhCAAIAIEAAP8AAAAAAAAAAAAAACwAAAAACAAIAAAIDwABCBxIsKDBgwgTKkwYEAA7"/></svg>', 100, 1, 0, False),
    ("image_pixelated", '<svg viewBox="0 0 100 100"><image width="100" height="100" image-rendering="pixelated" href="data:image/png;base64,iVBORw0KGgoAAAANSUhEUgAAAAQAAAAECAYAAACp8Z5+AAAAI0lEQVR4nE3HsQEAMAzDIJz/f1bXsiGSqNItLDXG/VncH8sDUiIU/oRwKUsAAAAASUVORK5CYII="/></svg>', 100, 1, 0, False),
    ("image_data_invalid", '<svg width="100" height="100"><image width="100" height="100" href="data:image/png;base64,@@@"/></svg>', 64, 4, 7, False),
    ("image_data_unknown", '<svg width="100" height="100"><image width="100" height="100" href="data:image/webp;base64,UklGRgAAAABXRUJQVlA4"/></svg>', 64, 4, 7, False),
    # gradients / clip / filtre (verifies vs librsvg par test_fx_librsvg.py)
    ("gradient_single_stop", '<svg width="100" height="100"><defs><linearGradient id="g"><stop offset="0" stop-color="red"/></linearGradient></defs><rect width="100" height="100" fill="url(#g)"/></svg>', 64, 1, 0, False),
    ("gradient_bbox", '<svg viewBox="0 0 100 100"><defs><linearGradient id="g" x1="0" y1="0" x2="1" y2="1"><stop offset="0" stop-color="#ff0000"/><stop offset="0.5" stop-color="#00ff00"/><stop offset="1" stop-color="#0000ff"/></linearGradient></defs><rect x="10" y="10" width="80" height="80" fill="url(#g)"/></svg>', 100, 1, 0, False),
    ("gradient_user_href", '<svg viewBox="0 0 100 100"><defs><linearGradient id="base" gradientUnits="userSpaceOnUse" x1="0" y1="0" x2="1" y2="0" gradientTransform="matrix(100,0,0,1,0,0)"><stop offset="0" style="stop-color:#ff0000"/><stop offset="1" style="stop-color:#0000ff;stop-opacity:0.5"/></linearGradient><linearGradient id="g" href="#base" x1="0" y1="0" x2="1" y2="0" gradientUnits="userSpaceOnUse"/></defs><rect width="100" height="100" fill="url(#g)"/></svg>', 100, 1, 0, False),
    ("gradient_spread", '<svg viewBox="0 0 100 100"><defs><linearGradient id="r" x1="0.4" x2="0.6" spreadMethod="reflect"><stop offset="0" stop-color="red"/><stop offset="1" stop-color="blue"/></linearGradient><linearGradient id="p" x1="0.4" x2="0.6" spreadMethod="repeat"><stop offset="0" stop-color="red"/><stop offset="1" stop-color="blue"/></linearGradient></defs><rect width="100" height="50" fill="url(#r)"/><rect y="50" width="100" height="50" fill="url(#p)"/></svg>', 100, 1, 0, False),
    ("gradient_stroke", '<svg viewBox="0 0 100 100"><defs><linearGradient id="g"><stop offset="0" stop-color="red"/><stop offset="1" stop-color="blue"/></linearGradient></defs><circle cx="50" cy="50" r="35" fill="none" stroke="url(#g)" stroke-width="12"/></svg>', 100, 1, 0, False),
    ("gradient_no_stops", '<svg viewBox="0 0 100 100"><defs><linearGradient id="g"/></defs><rect width="100" height="100" fill="url(#g)"/><rect x="25" y="25" width="50" height="50" fill="green"/></svg>', 64, 1, 0, False),
    ("radial_unsupported", '<svg viewBox="0 0 100 100"><defs><radialGradient id="g"><stop offset="0" stop-color="red"/></radialGradient></defs><rect width="100" height="100" fill="url(#g)"/></svg>', 64, 4, 5, False),
    ("clip_rect", '<svg viewBox="0 0 100 100"><defs><clipPath id="c"><rect x="10" y="10" width="50" height="80"/></clipPath></defs><rect width="100" height="100" fill="red" clip-path="url(#c)"/></svg>', 100, 1, 0, False),
    ("clip_group_ellipse", '<svg viewBox="0 0 100 100"><defs><clipPath id="c"><ellipse cx="50" cy="50" rx="40" ry="25" transform="rotate(30 50 50)"/></clipPath></defs><g clip-path="url(#c)"><rect width="100" height="100" fill="blue"/><circle cx="50" cy="50" r="20" fill="yellow"/></g></svg>', 100, 1, 0, False),
    ("clip_nested", '<svg viewBox="0 0 100 100"><defs><clipPath id="a"><rect width="70" height="100"/></clipPath><clipPath id="b"><rect x="30" width="70" height="100"/></clipPath></defs><g clip-path="url(#a)"><rect width="100" height="100" fill="red" clip-path="url(#b)"/></g></svg>', 100, 1, 0, False),
    ("clip_bbox_units", '<svg viewBox="0 0 100 100"><defs><clipPath id="c" clipPathUnits="objectBoundingBox"><circle cx="0.5" cy="0.5" r="0.4"/></clipPath></defs><rect x="10" y="20" width="80" height="60" fill="purple" clip-path="url(#c)"/></svg>', 100, 1, 0, False),
    ("clip_invalid_ref", '<svg viewBox="0 0 100 100"><rect width="100" height="100" fill="red" clip-path="url(#c)"/></svg>', 64, 1, 0, False),
    ("filter_blur", '<svg viewBox="0 0 100 100"><defs><filter id="f"><feGaussianBlur stdDeviation="4"/></filter></defs><rect x="35" y="35" width="30" height="30" fill="red" filter="url(#f)"/></svg>', 100, 1, 0, False),
    ("filter_clip_order", '<svg viewBox="0 0 100 100"><defs><filter id="f" x="-1" y="-1" width="3" height="3"><feGaussianBlur stdDeviation="5"/></filter><clipPath id="c"><rect width="50" height="100"/></clipPath></defs><rect x="40" y="40" width="20" height="20" fill="red" filter="url(#f)" clip-path="url(#c)"/></svg>', 100, 1, 0, False),
    ("filter_group", '<svg viewBox="0 0 100 100"><defs><filter id="f" x="-0.5" y="-0.5" width="2" height="2"><feGaussianBlur stdDeviation="3"/></filter></defs><g filter="url(#f)"><circle cx="40" cy="50" r="18" fill="blue"/><circle cx="62" cy="50" r="18" fill="red"/></g></svg>', 100, 1, 0, False),
    ("filter_invalid_ref", '<svg viewBox="0 0 100 100"><rect width="100" height="100" fill="red" filter="url(#f)"/></svg>', 64, 1, 0, False),
    ("filter_primitive_unsupported", '<svg viewBox="0 0 100 100"><defs><filter id="f"><feColorMatrix type="saturate" values="0"/></filter></defs><rect width="100" height="100" fill="red" filter="url(#f)"/></svg>', 64, 4, 6, False),
    ("mask_unsupported", '<svg viewBox="0 0 100 100"><defs><mask id="m"><rect width="100" height="100" fill="white"/></mask></defs><rect width="100" height="100" fill="red" mask="url(#m)"/></svg>', 64, 4, 6, False),
    ("dash_basic", '<svg viewBox="0 0 100 100"><line x1="0" y1="50" x2="100" y2="50" stroke="black" stroke-width="4" stroke-dasharray="5 5"/></svg>', 100, 1, 0, False),
    ("dash_single_closed", '<svg viewBox="0 0 200 100"><rect x="20" y="20" width="160" height="60" fill="none" stroke="black" stroke-width="2" style="stroke-dasharray:4"/></svg>', 200, 1, 0, False),
    ("dash_offset_odd", '<svg viewBox="0 0 200 60"><path d="M10 30 H190" stroke="black" stroke-width="6" stroke-dasharray="15 5 5" stroke-dashoffset="7" fill="none"/></svg>', 200, 1, 0, False),
    ("dash_zero_round", '<svg viewBox="0 0 200 60"><line x1="10" y1="30" x2="190" y2="30" stroke="black" stroke-width="10" stroke-linecap="round" stroke-dasharray="0 20"/></svg>', 200, 1, 0, False),
    ("dash_inherit", '<svg viewBox="0 0 100 100"><g stroke="black" stroke-width="3" stroke-dasharray="6 4" fill="none"><line x1="5" y1="30" x2="95" y2="30"/><line x1="5" y1="70" x2="95" y2="70" stroke-dasharray="none"/></g></svg>', 100, 1, 0, False),
    ("dash_fine", '<svg viewBox="0 0 100 100"><line x1="0" y1="50" x2="100" y2="50" stroke="black" stroke-width="6" stroke-dasharray="0.01 0.01"/></svg>', 100, 1, 0, False),
    ("style_element", '<svg viewBox="0 0 100 100"><style>.a{fill:red}</style><rect class="a" width="100" height="100"/></svg>', 64, 4, 9, False),
    # script/animation/foreignObject ignores, switch = 1er enfant
    # (rendu statique comme librsvg ; detail 10 historique, plus emis)
    ("script_ignored", '<svg viewBox="0 0 100 100"><script>alert(1)</script><rect width="100" height="100" fill="#ff0000"/></svg>', 64, 1, 0, False),
    ("animate_ignored", '<svg viewBox="0 0 100 100"><rect width="50" height="50" fill="#ff0000"><animate attributeName="x" from="0" to="50" dur="1s"/></rect><g><animateTransform attributeName="transform" type="translate" from="0 0" to="50 0" dur="1s"/><rect x="50" y="50" width="50" height="50" fill="#0000ff"/></g></svg>', 64, 1, 0, False),
    ("switch_first", '<svg viewBox="0 0 100 100"><switch><rect width="100" height="100" fill="#ff0000"/><rect width="100" height="100" fill="#00ff00"/></switch></svg>', 64, 1, 0, False),
    ("foreign_ignored", '<svg viewBox="0 0 100 100"><foreignObject width="100" height="100"><div xmlns="http://www.w3.org/1999/xhtml">hi</div></foreignObject><rect width="50" height="100" fill="#ff0000"/></svg>', 64, 1, 0, False),
    ("use_external", '<svg viewBox="0 0 100 100"><use href="other.svg#x"/></svg>', 64, 4, 8, False),
    ("use_notfound", '<svg viewBox="0 0 100 100"><use href="#nope"/></svg>', 64, 4, 8, False),
    ("use_cycle", '<svg viewBox="0 0 100 100"><defs><g id="a"><use href="#b"/></g><g id="b"><use href="#a"/></g></defs><use href="#a"/></svg>', 64, 4, 8, False),
    ("not_svg", '<html><body>hi</body></html>', 64, 0, 2, False),
    ("garbage", 'not xml at all {{{', 64, 0, 2, False),
    ("truncated_tag", '<svg viewBox="0 0 100 100"><rect width="100"', 64, 0, 1, False),
    ("bad_path", '<svg viewBox="0 0 100 100"><path d="M10 10 X20 20"/></svg>', 64, 0, 15, False),
    ("bad_transform", '<svg viewBox="0 0 100 100"><g transform="frobnicate(2)"><rect width="10" height="10"/></g></svg>', 64, 0, 15, False),
    ("bad_viewbox", '<svg viewBox="0 0 0 100"><rect width="10" height="10"/></svg>', 64, 1, 0, False),
]


def main():
    os.makedirs(CORPUS, exist_ok=True)
    manifest = []
    for name, svg, thumb, rc, detail, ref in CASES:
        fn = name + ".svg"
        with open(os.path.join(CORPUS, fn), "w") as f:
            f.write(svg)
        manifest.append({"name": name, "file": fn, "thumb": thumb,
                         "rc": rc, "detail": detail, "ref": ref})
    with open(os.path.join(CORPUS, "manifest.json"), "w") as f:
        json.dump(manifest, f, indent=1)
    print(f"{len(manifest)} cas -> {CORPUS}")


if __name__ == "__main__":
    main()
