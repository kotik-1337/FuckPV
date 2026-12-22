import json, html
from pathlib import Path
from PIL import Image, ImageDraw

root = Path(__file__).resolve().parent
raw = root / 'assets_raw'
rows = [json.loads(l) for l in (root / 'manifest.jsonl').read_text(encoding='utf-8').splitlines() if l.strip()]

# contact sheet (local, ignored)
gal = raw / 'gallery'
gal.mkdir(exist_ok=True)
thumbs = []
for r in rows:
    p = root / r['local_path']
    if not p.exists():
        p = raw / r['local_path']
    if not p.exists():
        continue
    try:
        im = Image.open(p).convert('RGB')
        im.thumbnail((320, 240))
        thumbs.append((r, im))
    except Exception:
        pass
if thumbs:
    cols = 4
    cell_w, cell_h = 340, 300
    rows_n = (len(thumbs) + cols - 1) // cols
    sheet = Image.new('RGB', (cols * cell_w, rows_n * cell_h), 'white')
    d = ImageDraw.Draw(sheet)
    for i, (r, im) in enumerate(thumbs):
        x = (i % cols) * cell_w + 10
        y = (i // cols) * cell_h + 10
        sheet.paste(im, (x, y))
        d.text((x, y + 245), f"{r['id']} | {r['width']}x{r['height']} | {r['status']}", fill='black')
        d.text((x, y + 260), f"{r['license_class']} | {r.get('license','')[:34]}", fill='black')
    sheet.save(gal / 'contact_sheet.png')
    print('contact sheet:', gal / 'contact_sheet.png', len(thumbs))

# HTML gallery (local viewer)
cards = []
for r in rows:
    src = '../' + r['local_path'].replace('\\', '/')
    cards.append(f"""<div class="card"><img src="{html.escape(src)}" alt="{html.escape(r['id'])}" loading="lazy">
<div class="meta"><b>{html.escape(r['id'])}</b> — <span class="st {html.escape(r['status'])}">{html.escape(r['status'])}</span><br>
{r['width']}×{r['height']} ({r['megapixels']} МП) · {html.escape(r['license_class'])} · {html.escape(r.get('license',''))}<br>
{html.escape(r.get('title',''))[:120]}<br>
<a href="{html.escape(r['page_url'])}">страница-источник</a> · <code>{html.escape(r['sha256'][:16])}…</code><br>
<span class="reason">{html.escape(r.get('reason','') or r.get('notes',''))}</span></div></div>""")

doc = f"""<!doctype html><html lang="ru"><head><meta charset="utf-8"><title>RESEARCH-10 — галерея кандидатов (локально)</title>
<style>body{{font-family:Segoe UI,Arial,sans-serif;margin:24px;background:#f4f4f4}}.grid{{display:flex;flex-wrap:wrap;gap:16px}}
.card{{background:#fff;border:1px solid #ccc;border-radius:8px;padding:10px;width:340px}}.card img{{max-width:320px;max-height:240px;display:block;margin:0 auto 8px}}
.meta{{font-size:13px;line-height:1.35}}.st{{font-weight:bold}}.accepted{{color:#0a7a0a}}.rejected_lowres{{color:#b35c00}}.rejected_out_of_scope,.rejected_duplicate{{color:#a00}}.reason{{color:#555}}
</style></head><body>
<h1>RESEARCH-10-level-sshges — кандидаты локации (локальная галерея)</h1>
<p>Локация: Драмтеатр им. М. Ю. Лермонтова, Абакан; площадь и фонтан рядом. Строк: {len(rows)}; accepted: {sum(1 for r in rows if r['status']=='accepted')}.</p>
<p>Файлы лежат в <code>assets_raw/</code> (не коммитятся). Галерея открывается локально; см. report.md.</p>
<div class="grid">{''.join(cards)}</div></body></html>"""
(root / 'gallery.html').write_text(doc, encoding='utf-8')
print('gallery written', root / 'gallery.html')
