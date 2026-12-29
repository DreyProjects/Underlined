# Underlined

Convierte los subrayados y las notas de un PDF en un resumen para repasar. Para Windows 10 y 11.

**[Descargar la última versión](https://github.com/DreyProjects/Underlined/releases/latest)**: no hace falta instalar nada más.

![Lista de subrayados agrupados por capítulo, con las notas al margen](capturas/lista-claro.png)

| Modo repaso | Tema oscuro |
|---|---|
| ![Una sola marca en grande sobre su color](capturas/repaso.png) | ![La misma lista con el tema oscuro](capturas/lista-oscuro.png) |

Desarrollado por DreyProjects. Lee los subrayados con [pdfannots](https://github.com/0xabu/pdfannots).

## Uso

Abre `Underlined.exe` y elige un PDF, o arrástralo a la ventana.

- **Libros recientes**: los últimos 8 PDF aparecen al abrir la app y al pulsar «Inicio». La × quita un
  libro de la lista y «Borrar todo» los quita todos. Los PDF no se tocan. Solo se guardan las
  rutas, en `%LOCALAPPDATA%\Underlined\recents.txt`.
- **Buscar** (Ctrl+F): filtra por texto, nota o capítulo, sin importar acentos ni mayúsculas. Esc la borra.
- **Seleccionar**: doble clic en un subrayado o en una nota lo selecciona completo. También puedes arrastrar.
- **Copiar**: Ctrl+C o clic derecho. «Copiar todo» copia todas las marcas visibles.
- **Guardar** (Ctrl+S): guarda las marcas visibles en Markdown o texto.
- **Abrir en la página**: pulsa el «pág. 84» de una marca. Usa tu lector de PDF si sabe abrir en una
  página (Edge, Chrome, Brave, Vivaldi, Firefox, Acrobat, Foxit, PDF-XChange o SumatraPDF); si no, usa Edge.
- **Repasar**: muestra una marca a la vez, en grande y sobre su color. Avanza con las flechas del
  teclado, la barra espaciadora o las flechas de la pantalla. Esc vuelve a la lista. Si hay una
  búsqueda, repasa solo esos resultados.
  «Al azar» mezcla el orden, sin repetir ninguna marca.
- **Colores**: pulsa un círculo para ver solo las marcas de ese color, y otra vez para verlas todas.
  Se combina con Buscar, y afecta a Repasar, Copiar todo y Guardar.
- **Capítulos**: un clic lleva a ese capítulo. Si el PDF no tiene índice, se agrupa por páginas.
- **Tamaño de letra**: Ctrl y la rueda del ratón, del 80 % al 200 %. También se recuerda.
- **Tema e idioma**: claro u oscuro, español o inglés. Se recuerdan en
  `%LOCALAPPDATA%\Underlined\settings.ini`.
- **Información** (ⓘ, arriba a la izquierda): versión, novedades y actualizaciones. Desde ahí se puede
  actualizar `pdfannots`. La app solo se conecta a internet al pulsar esos botones.

## Instalar

Para Windows 10 y 11 de 64 bits. Descarga de [Releases](https://github.com/DreyProjects/Underlined/releases) el
instalador o el ZIP portable. No hace falta nada más: Python y `pdfannots` vienen incluidos.

El programa no está firmado, así que Windows puede mostrar un aviso al abrirlo.

## Compilar

Con CMake, Ninja y MinGW (g++):

    cmake -G Ninja -B build -DCMAKE_BUILD_TYPE=Release
    cmake --build build

## Código

Todo es C++ con las librerías de Windows (Direct2D y DirectWrite para dibujar).

- `src/main.cpp`: la ventana y la barra lateral.
- `src/document_view.cpp`: la vista de lectura, la selección y el desplazamiento.
- `src/graphics.cpp`: colores de cada tema y tipografías.
- `src/strings.h`: textos en español e inglés.
- `src/settings.cpp`: preferencias guardadas.
- `src/extractor.cpp`: ejecuta pdfannots y recoge el resultado.
- `src/chapters.h`: ajuste en Python que corrige a qué capítulo asigna pdfannots cada marca.
- `src/recents.cpp`: guarda la lista de libros recientes.
- `src/open_pdf.cpp`: abre el PDF en una página.
- `src/info_view.cpp`: la pantalla de información.
- `src/updates.cpp`: busca versiones nuevas y actualiza pdfannots.
- `instalador/preparar_lector.py`: crea la carpeta `lector`, con Python y pdfannots.
- `src/json.h`: interpreta el JSON que devuelve pdfannots.

## Publicar otra versión

1. Cambia el número y la fecha en `src/version.h`, y las novedades en `src/strings.h`.
2. Compila y copia `Underlined.exe` a la carpeta del proyecto.
3. Crea la carpeta `lector` con un Python oficial: `python instalador/preparar_lector.py`
4. Ejecuta `instalador/empaquetar.ps1` (necesita [Inno Setup 6](https://jrsoftware.org/isdl.php)). Crea en
   `publicar/` el instalador y el ZIP.
5. Crea una *release* en GitHub con una etiqueta del tipo `v1.1` y adjunta los dos archivos.

La app compara su versión con la última *release* al pulsar «Buscar actualizaciones».

## Licencia

[MIT](LICENSE). Las descargas incluyen Python, `pdfannots`, `pdfminer.six` y otros programas libres de otros autores, cada
uno con su licencia dentro de la carpeta `lector`.
