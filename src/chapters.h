// Ajuste que se aplica a pdfannots al ejecutarlo, sin modificar su instalación.
// Corrige a qué capítulo se asigna cada marca:
//  - pdfannots ignora las entradas del índice que apuntan a una página entera (/Fit, /FitH...).
//  - Si el inicio del capítulo y la marca están junto a la misma línea, los ordena por su
//    posición horizontal y la marca puede acabar en el capítulo anterior.
// Si una versión futura de pdfannots cambia por dentro, el ajuste se omite y todo sigue funcionando.
#pragma once

// No puede contener comillas dobles: se pasa a python.exe entre comillas.
inline const wchar_t CHAPTERS_SCRIPT[] = LR"PY(
import sys
sys.path[:] = [p for p in sys.path if p]  # no cargar modulos de la carpeta actual
import pdfannots, pdfannots.cli

def adjust():
    from pdfannots.types import Document, Outline
    from pdfminer.pdfpage import PDFPage
    from pdfminer.pdftypes import PDFObjRef, resolve1
    from pdfminer.psparser import PSLiteral
    pdfannots._get_outlines
    original = Document.nearest_outline

    def number(v):
        return isinstance(v, (int, float))

    def destination(doc, dest, action):
        if dest is None and action:
            action = resolve1(action)
            if isinstance(action, dict) and getattr(action.get('S'), 'name', None) == 'GoTo':
                dest = action.get('D')
        for _ in range(5):
            if isinstance(dest, PDFObjRef):
                dest = resolve1(dest)
            elif isinstance(dest, bytes):
                dest = doc.get_dest(dest)
            elif isinstance(dest, PSLiteral):
                dest = doc.get_dest(dest.name)
            elif isinstance(dest, dict):
                dest = dest['D']
        page, kind, args = dest[0], dest[1].name, [resolve1(v) for v in dest[2:]]
        x = y = None
        if kind == 'XYZ':
            x, y = (args + [None, None])[:2]
        elif kind in ('FitH', 'FitBH') and args:
            y = args[0]
        elif kind == 'FitR' and len(args) == 4:
            x, y = args[0], args[3]
        return page, ((x if number(x) else 0, y) if number(y) else None)

    def outlines(doc):
        pages = None
        for order, (_, title, dest, action, _) in enumerate(doc.get_outlines()):
            if pages is None:
                pages = [p.pageid for p in PDFPage.create_pages(doc)]
            try:
                page, target = destination(doc, dest, action)
                exists = page.objid in pages if isinstance(page, PDFObjRef) else 0 <= page < len(pages)
                if not exists:
                    continue
                outline = Outline(title, page, target)
                outline.order = order
            except Exception:
                continue  # entrada rota: se omite solo esa
            yield outline

    def starts_before(chapter, mark):
        column = 0.35 * mark.page.mediabox.get_width()
        above = chapter.y - mark.y
        if above >= -3 and chapter.x <= mark.x + column:
            return True   # empieza mas arriba, y no en una columna posterior
        if -30 < above < -3:
            return False  # empieza justo debajo de la linea marcada
        return chapter < mark

    def nearest_outline(self, pos):
        try:
            for n in range(pos.page.pageno, -1, -1):
                found = [o for o in self.pages[n].outlines if n < pos.page.pageno or starts_before(o.pos, pos)]
                if found:
                    return max(found, key=lambda o: o.order)
            return None
        except Exception:
            return original(self, pos)

    pdfannots._get_outlines = outlines
    Document.nearest_outline = nearest_outline

try:
    adjust()
except Exception:
    pass
pdfannots.cli.main()
)PY";
