// Textos de la interfaz en español e inglés.
// Los subrayados, las notas y los capítulos salen del PDF y no se traducen.
#pragma once

struct Strings {
    const wchar_t *search, *home, *openFirst, *open, *cancel, *copyAll, *save, *review, *reviewExit, *shuffle, *recentTitle, *recentClear, *recentRemoved;
    const wchar_t *light, *dark;
    const wchar_t *pageShort, *page, *note, *noteOnly;
    const wchar_t *mark, *marks, *of, *color, *size;
    const wchar_t *welcomeTitle, *welcomeBody;
    const wchar_t *reading, *readingBody;
    const wchar_t *noMarks, *noMatches;
    const wchar_t *copied, *copyFailed, *savedAs, *busy, *pdfMissing, *pdfNotOpened;
    const wchar_t *menuCopy, *menuSelectAll;
    const wchar_t *pdfFilter, *saveFilter, *saveSuffix;
    const wchar_t *errorTitle, *errorNotFound, *errorStart, *errorRead, *errorOutput, *errorDetail;
    const wchar_t *saveErrorTitle, *saveError;
};

inline const Strings SPANISH = {
    L"Buscar", L"Inicio", L"Abrir PDF", L"Abrir otro PDF", L"Cancelar", L"Copiar todo", L"Guardar", L"Repasar", L"Volver a la lista", L"Al azar", L"Libros recientes", L"Borrar todo",
    L"Quitado de la lista. El PDF sigue en su carpeta.",
    L"Claro", L"Oscuro",
    L"pág.", L"Página", L"Nota", L"Solo nota",
    L"marca", L"marcas", L"de", L"Color", L"Tamaño:",
    L"Abre un PDF", L"Pulsa «Abrir PDF» o arrastra un archivo a esta ventana para ver sus subrayados.",
    L"Leyendo el PDF…", L"Un libro grande puede tardar varios minutos.",
    L"Este PDF no tiene marcas guardadas. Subraya con la herramienta de resaltar de tu lector y guarda el archivo.",
    L"Ninguna marca coincide. Cambia o borra la búsqueda.",
    L"Copiado:", L"No se pudo copiar. Otro programa está usando el portapapeles.", L"Guardado en",
    L"Espera a que termine la lectura o cancélala.",
    L"No se encuentra el PDF. Puede que lo hayas movido o renombrado.", L"No se pudo abrir el PDF.",
    L"Copiar\tCtrl+C", L"Seleccionar todo\tCtrl+A",
    L"Documentos PDF (*.pdf)\0*.pdf\0Todos los archivos\0*.*\0", L"Markdown (*.md)\0*.md\0Texto (*.txt)\0*.txt\0",
    L" - subrayados",
    L"No se pudo leer el PDF", L"No se encontró pdfannots. Instálalo con:\n\npip install pdfannots",
    L"No se pudo iniciar pdfannots.",
    L"pdfannots no pudo leer este archivo. Puede estar dañado, protegido con contraseña o no ser un PDF.",
    L"pdfannots devolvió una respuesta que no se pudo interpretar.", L"Detalle:",
    L"No se pudo guardar", L"No se pudo escribir el archivo. Prueba con otra carpeta.",
};

inline const Strings ENGLISH = {
    L"Search", L"Home", L"Open PDF", L"Open another PDF", L"Cancel", L"Copy all", L"Save", L"Review", L"Back to list", L"Shuffle", L"Recent books", L"Clear all",
    L"Removed from the list. The PDF is still in its folder.",
    L"Light", L"Dark",
    L"p.", L"Page", L"Note", L"Note only",
    L"highlight", L"highlights", L"of", L"Color", L"Size:",
    L"Open a PDF", L"Choose “Open PDF” or drag a file onto this window to see its highlights.",
    L"Reading the PDF…", L"A large book can take several minutes.",
    L"This PDF has no saved highlights. Use your reader's highlight tool, then save the file.",
    L"No highlights match. Change or clear the search.",
    L"Copied:", L"Couldn't copy. Another program is using the clipboard.", L"Saved to",
    L"Wait for the current PDF to finish, or cancel it.",
    L"The PDF can't be found. It may have been moved or renamed.", L"The PDF couldn't be opened.",
    L"Copy\tCtrl+C", L"Select all\tCtrl+A",
    L"PDF documents (*.pdf)\0*.pdf\0All files\0*.*\0", L"Markdown (*.md)\0*.md\0Text (*.txt)\0*.txt\0",
    L" - highlights",
    L"Couldn't read the PDF", L"pdfannots was not found. Install it with:\n\npip install pdfannots",
    L"Couldn't start pdfannots.",
    L"pdfannots couldn't read this file. It may be damaged, password-protected, or not a PDF.",
    L"pdfannots returned a response that couldn't be understood.", L"Details:",
    L"Couldn't save", L"The file couldn't be written. Try another folder.",
};

// Pantalla de información. «%» se sustituye por un número de versión.
struct InfoStrings {
    const wchar_t *button, *developedBy, *version, *lastUpdate;
    const wchar_t *checkApp, *download, *checking, *appCurrent, *appAvailable, *unreachable, *notPublished;
    const wchar_t *toolTitle, *toolAbout, *toolInstalled, *toolMissing, *checkTool, *updateTool, *updating;
    const wchar_t *toolCurrent, *toolAvailable, *toolUpdated, *toolFailed, *waitReading, *waitUpdate;
    const wchar_t* newsTitle;
    const wchar_t* news[7];
};

inline const InfoStrings SPANISH_INFO = {
    L"Información", L"Desarrollado por", L"Versión", L"Última actualización:",
    L"Buscar actualizaciones", L"Descargar la versión %", L"Buscando…", L"Tienes la última versión.",
    L"Hay una versión nueva: %.", L"No se pudo comprobar. Revisa tu conexión a internet y vuelve a intentarlo.",
    L"Todavía no hay versiones publicadas para descargar.",
    L"Lector de subrayados", L"Underlined lee los subrayados con pdfannots, un programa libre de otros autores.",
    L"pdfannots instalado: versión", L"pdfannots no está instalado. Instálalo con: pip install pdfannots",
    L"Buscar actualización de pdfannots", L"Actualizar pdfannots a la %", L"Actualizando pdfannots… No cierres la app.",
    L"Tienes el último pdfannots.", L"Hay un pdfannots nuevo: %.", L"pdfannots se actualizó a la versión %.",
    L"No se pudo actualizar pdfannots.", L"Podrás actualizarlo cuando termine la lectura del PDF.",
    L"Espera a que termine la actualización de pdfannots.",
    L"Novedades de la versión %",
    {L"Tus subrayados como un resumen por capítulos, con tus notas al margen.",
     L"Búsqueda y filtro por color.",
     L"Modo repaso: una marca a la vez, en orden o al azar.",
     L"Abre el PDF en la página de cada subrayado.",
     L"Copia tus marcas o guárdalas en Markdown o texto.",
     L"Libros recientes en la pantalla de inicio.",
     L"Tema claro u oscuro, español o inglés y tamaño de letra ajustable."},
};

inline const InfoStrings ENGLISH_INFO = {
    L"About", L"Developed by", L"Version", L"Last updated:",
    L"Check for updates", L"Download version %", L"Checking…", L"You have the latest version.",
    L"A new version is available: %.", L"Couldn't check. Check your internet connection and try again.",
    L"No versions have been published for download yet.",
    L"Highlight reader", L"Underlined reads highlights with pdfannots, a free program by other authors.",
    L"pdfannots installed: version", L"pdfannots is not installed. Install it with: pip install pdfannots",
    L"Check for a pdfannots update", L"Update pdfannots to %", L"Updating pdfannots… Don't close the app.",
    L"You have the latest pdfannots.", L"A new pdfannots is available: %.", L"pdfannots was updated to version %.",
    L"Couldn't update pdfannots.", L"You can update it when the PDF has finished loading.",
    L"Wait for the pdfannots update to finish.",
    L"What's new in version %",
    {L"Your highlights as a summary by chapter, with your notes in the margin.",
     L"Search and filter by color.",
     L"Review mode: one highlight at a time, in order or shuffled.",
     L"Opens the PDF at the page of each highlight.",
     L"Copy your highlights or save them as Markdown or text.",
     L"Recent books on the home screen.",
     L"Light or dark theme, Spanish or English, and adjustable text size."},
};
