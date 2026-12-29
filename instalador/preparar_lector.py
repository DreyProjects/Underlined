"""Crea la carpeta "lector": un Python mínimo y aislado con pdfannots.

Va junto a Underlined.exe para que nadie tenga que instalar Python. Se ejecuta con un
Python oficial de Windows de 64 bits, del que copia lo necesario:

    python instalador/preparar_lector.py
"""
import compileall
import pathlib
import shutil
import subprocess
import sys
import tempfile
import zipfile

PROJECT = pathlib.Path(__file__).resolve().parent.parent
TARGET = PROJECT / 'lector'
PYTHON = pathlib.Path(sys.base_prefix)
TAG = f'python{sys.version_info.major}{sys.version_info.minor}'

# Partes de Python que un lector de PDF no usa.
SKIP_MODULES = {'test', 'idlelib', 'tkinter', 'turtledemo', 'ensurepip', 'site-packages', '__pycache__',
                'pydoc_data', 'turtle.py', 'venv', 'sqlite3', 'curses', '__phello__', 'msilib', 'lib2to3'}
SKIP_DLLS = ('_test', '_tkinter', 'tcl', 'tk', 'sqlite3', '_sqlite3', '_ctypes_test', 'xxlimited', 'winsound')


def compile_folder(folder: pathlib.Path, **options) -> None:
    # Se entrega ya compilado: arranca antes y no escribe archivos al usarse.
    compileall.compile_dir(folder, quiet=2, force=True,
                           invalidation_mode=__import__('py_compile').PycInvalidationMode.UNCHECKED_HASH, **options)


def main() -> None:
    if sys.platform != 'win32' or sys.maxsize < 2**32:
        sys.exit('Hace falta un Python de 64 bits para Windows.')
    shutil.rmtree(TARGET, ignore_errors=True)
    TARGET.mkdir()

    for name in ('python.exe', f'{TAG}.dll', 'python3.dll', 'vcruntime140.dll', 'vcruntime140_1.dll', 'LICENSE.txt'):
        if (PYTHON / name).exists():
            shutil.copy2(PYTHON / name, TARGET)
    for item in (PYTHON / 'DLLs').iterdir():
        if item.suffix in ('.pyd', '.dll') and not item.name.lower().startswith(SKIP_DLLS):
            shutil.copy2(item, TARGET)

    with tempfile.TemporaryDirectory() as temp:
        library = pathlib.Path(temp) / 'Lib'
        shutil.copytree(PYTHON / 'Lib', library, ignore=lambda folder, names: [n for n in names if n in SKIP_MODULES])
        compile_folder(library, legacy=True, stripdir=str(library))
        with zipfile.ZipFile(TARGET / f'{TAG}.zip', 'w', zipfile.ZIP_DEFLATED, compresslevel=9) as z:
            for file in sorted(library.rglob('*.pyc')):
                z.write(file, file.relative_to(library))

    # Con este archivo, Python ignora cualquier otro Python, paquete o variable del equipo.
    (TARGET / f'{TAG}._pth').write_text(f'{TAG}.zip\n.\nlib\n', encoding='ascii')

    # pip se guarda sin desempaquetar: solo sirve para actualizar pdfannots desde la app.
    wheel = next((PYTHON / 'Lib/ensurepip/_bundled').glob('pip-*.whl'))
    shutil.copy2(wheel, TARGET / 'pip.whl')

    subprocess.run([TARGET / 'python.exe', '-X', 'utf8', TARGET / 'pip.whl/pip', 'install', '--quiet', '--no-input',
                    '--disable-pip-version-check', '--only-binary', ':all:', '--target', TARGET / 'lib', 'pdfannots'],
                   check=True)
    shutil.rmtree(TARGET / 'lib/bin', ignore_errors=True)  # accesos directos que apuntan a esta carpeta
    compile_folder(TARGET / 'lib', stripdir=str(TARGET / 'lib'))

    size = sum(f.stat().st_size for f in TARGET.rglob('*') if f.is_file()) / 2**20
    version = subprocess.run([TARGET / 'python.exe', '-m', 'pdfannots', '--version'], capture_output=True, text=True, check=True)
    print(f'{version.stdout.strip()} con Python {sys.version.split()[0]}: {size:.0f} MB en {TARGET}')


if __name__ == '__main__':
    main()
