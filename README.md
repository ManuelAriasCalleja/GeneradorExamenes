# Generador de exámenes tipo test

Programa en C++/Qt 6 que genera exámenes tipo test eligiendo al azar preguntas de una base de datos SQLite,
con el número de preguntas que se indique de cada tema. Para que varias personas trabajen a la vez en el mismo banco,
este puede estar también en un servidor PostgreSQL (ver «Un banco en un servidor»).

Vale para cualquier asignatura, y para varias a la vez: cada banco (base de datos) lleva el nombre de su asignatura,
sus temas, tantos como tenga, sus repartos de preguntas por tema, su historial de convocatorias (así, al generar se
evitan las preguntas de las convocatorias de esa asignatura) y las opciones de sus exámenes: la lista de exámenes de
la convocatoria, las instrucciones, las opciones al elegir las preguntas, la puntuación y la carpeta donde se
exportan (`BaseDatos::opciones()`, con la carpeta relativa a la del banco). Un banco que aún no tiene sus opciones
toma la primera vez las de la ventana, salvo la carpeta de las exportaciones, que es la del banco (o la que se usaba,
si es el último banco que se abrió). Los bancos de versiones anteriores, que no guardaban esos datos, se ponen
al día al abrirlos: se les ponen el nombre, los repartos y la forma de la referencia al libro de cada tema que el
programa daba entonces por hechos (`PRAGMA user_version` 1).

## Compilar y ejecutar

Requisitos: Qt 6 (módulos Widgets, Sql con el driver SQLite y PrintSupport), CMake ≥ 3.19 y un compilador C++17.
En Debian/Ubuntu: `sudo apt install qt6-base-dev libqt6sql6-sqlite qt6-tools-dev qt6-l10n-tools cmake g++`.
`qt6-tools-dev` y `qt6-l10n-tools` (Qt Linguist) compilan las traducciones; sin ellas, el programa solo sale en
castellano (ver «Idiomas»). Opcionalmente, Qt PDF (6.4 o posterior; `qt6-pdf-dev`) para leer los PDF de los
exámenes anteriores; sin él, se pega su texto. Para los bancos en un servidor, el driver PostgreSQL de Qt
(`libqt6sql6-psql`); sin él, el programa funciona igual con ficheros y el diálogo de conexión dice qué falta.

```sh
cmake -S . -B build
cmake --build build
./build/GeneradorExamenes            # o: ./build/GeneradorExamenes ruta/del/banco.db (o postgresql://…)
```

Las preguntas no están en el repositorio (ver «Bancos de preguntas»). El programa abre el último banco de
preguntas que se abrió; la primera vez, o si se ha movido, pregunta cuál abrir o si crear uno nuevo. La ruta
del último banco (los diálogos para abrir o crear un banco empiezan en su carpeta), el idioma de la interfaz, la
duración de los exámenes de práctica y una copia de las opciones del último banco se guardan en un fichero de configuración:
`~/.config/UNED/GeneradorExamenes.conf` en Linux, `%APPDATA%\UNED\GeneradorExamenes.ini` en Windows y
`~/.config/UNED/GeneradorExamenes.ini` en macOS (el diálogo *Ayuda → Acerca de* dice cuál es). Hasta la versión 1.0 el programa se llamaba `GeneradorExamenesFI`
y la configuración estaba en `UNED-FI/GeneradorExamenesFI`: si la nueva está vacía, al arrancar se copia de allí.

Para tenerlo en el menú del escritorio (Cinnamon, GNOME, KDE…) con su icono: `herramientas/instalar_lanzador.sh`
(con `--quitar`, se desinstala), sin instalar el programa: el lanzador apunta a `build/GeneradorExamenes`; si hay una copia en el
escritorio, también la actualiza. Si se mueve el proyecto, hay que volver a ejecutarlo.

En Windows se compila igual con CMake (o desde Qt Creator), con Qt 6 para MinGW o MSVC. Sale como aplicación
gráfica, sin ventana de consola, y el `.exe` lleva el icono (`recursos/icono.rc`). Si el Qt instalado incluye Qt PDF,
se usa para leer los PDF de los exámenes anteriores y `windeployqt` lo copia al paquete; si no, esos exámenes se
registran pegando su texto.

Para llevarlo a otros ordenadores con Windows, se prepara un paquete (compilado en Release):

```bat
cmake --build build --target paquete
```

Deja `build\GeneradorExamenes-<versión>-windows.zip`, con una carpeta que contiene el programa, las bibliotecas de Qt
que necesita (las copia `windeployqt`, con las traducciones al castellano de los diálogos), las del compilador
(MinGW o Visual Studio), los avisos y textos de las licencias (carpeta `licencias`: Qt va con la LGPL v3, y en
`licencias/terceros` van las del MinGW) y un `LEEME.txt` para quien lo reciba (`recursos/LEEME_windows.txt`). Se descomprime y
funciona sin instalar nada; no lleva preguntas. Desde Qt Creator: *Proyectos → Compilar → Pasos de compilación*,
marcar el objetivo `paquete`. Para comprobar que no falta nada, conviene probarlo en un ordenador sin Qt.

El paquete también se prepara en GitHub, sin un Windows a mano (`.github/workflows/windows.yml`): *Actions → Paquetes
para Windows y macOS → Run workflow*. Compila con Qt 6.8 y el MinGW del instalador de Qt (con Qt PDF), pasa las pruebas y deja
el zip para descargar en la página de la ejecución, durante 30 días. Al subir una etiqueta de versión
(`git tag v1.1 && git push origin v1.1`) se lanza solo y publica además una *release* con el zip y el `.dmg` de
macOS, si los dos han ido bien; el paquete de Linux se añade después. No se lanza con cada `push`.

El mismo flujo prepara el paquete de macOS, `GeneradorExamenes-<versión>-macos.dmg`, para procesadores Apple e Intel
(macOS 13 o posterior), con Qt 6.11, el objetivo `paquete` de CMake (`cmake/paquete_macos.cmake`) y un `LEEME.txt`
(`recursos/LEEME_macos.txt`). No lleva la firma de pago de Apple, así que la primera vez hay que permitirlo en
*Ajustes del Sistema → Privacidad y seguridad*. Lleva también la carpeta `licencias`, dentro de la aplicación y junto a
ella en el `.dmg`. Se publica en las versiones aunque nadie lo haya probado todavía en un Mac de verdad: su `LEEME.txt`
lo avisa y pide que se diga en GitHub lo que no funcione.

El paquete de Linux, `GeneradorExamenes-<versión>-linux-x86_64.tar.gz`, para equipos de 64 bits con Ubuntu 22.04,
Debian 12 o posteriores, no sale del flujo de GitHub: se prepara con `empaquetado/linux/generar.sh [etiqueta-o-commit]`,
que necesita Docker. Compila lo que hay en git de ese commit (los bancos no pueden colarse) en un Ubuntu 22.04 con
Qt 6.8.3, pasa las pruebas, junta el programa con las bibliotecas que no suelen venir instaladas (con sus licencias en
`licencias/terceros`) y lo abre de verdad en Ubuntu 22.04 y 24.04, Debian 12 y 13 y Fedora 43. Deja el paquete en
`empaquetado/linux/trabajo/salida` (fuera de git), y se añade a mano a la versión: `gh release upload v1.3 <paquete>`.

### Compilar e instalar con un script

`compilar.sh` (Linux) y `compilar.bat` (Windows, o `compilar.ps1` desde PowerShell) hacen todo de una vez: compilan en
Release en `build/`, pasan las pruebas automáticas y, si pasan, instalan el programa para el usuario actual, sin
permisos de administrador. Si había una versión instalada, la sustituyen.

- Linux: `./compilar.sh`. Instala el ejecutable en `~/.local/bin`, su icono y el lanzador en el menú del escritorio
  (en Cinnamon, en *Educación*) y en el escritorio, marcado como de confianza. Opciones: `--prefijo DIR` (otro sitio,
  con `sudo` si hace falta), `--sin-escritorio`, `--sin-pruebas`, `--sin-instalar` y `--desinstalar`.
- Windows: doble clic en `compilar.bat`. Busca Qt 6 en `C:\Qt` (el más reciente, preferiblemente el de MinGW, con el
  compilador, CMake y Ninja que trae el instalador de Qt en `C:\Qt\Tools`; con el de Visual Studio, usa el Visual Studio
  instalado) e instala el programa con sus bibliotecas (las copia `windeployqt`) en
  `%LOCALAPPDATA%\Programs\GeneradorExamenes`, con accesos directos en el menú Inicio y en el escritorio. Parámetros: `-Qt C:\Qt\6.8.3\mingw_64`
  (otro Qt), `-Destino`, `-SinEscritorio`, `-SinPruebas`, `-SinInstalar` y
  `-Desinstalar`.

Desinstalar no toca la configuración ni los bancos. Los dos scripts usan las reglas de instalación de CMake, así que
también vale `cmake --install build --prefix <carpeta>`.

### Pruebas automáticas

```sh
ctest --test-dir build --output-on-failure
```

Están en `tests/`, con Qt Test (incluido en `qt6-base-dev`), y tardan unos segundos. Comprueban el generador
(reparto por tema, variantes y pseudorrepetidas, reparto de la correcta, preguntas ya usadas, cambio de una pregunta), el comprobador de
estilo, el formato de los enunciados (y el resaltado de su código), la base de datos (JSON, copia de seguridad, transacciones, historial, temas),
la maqueta (que un examen de 10 preguntas quepa en un folio, y la versión con letra grande) y las exportaciones, las
parecidas, el cuestionario de Moodle, la lectura de los exámenes anteriores (texto, PDF y nombre del fichero), los
recorridos principales de la interfaz y la ayuda (que tenga los apartados a
los que lleva cada ventana y que sus enlaces lleven a algún sitio), el comprobador de los JSON (errores con su línea,
los ejemplos y que el esquema JSON diga lo mismo que él) y los idiomas (la interfaz en inglés, los exámenes y Moodle
en el idioma del banco, las pautas de estilo de cada idioma y que la traducción esté completa). Usan preguntas inventadas (`tests/datos_prueba.h`); la de los bancos reales (`prueba_bancos_reales`)
trabaja con una copia de cada uno y se salta si no están los enlaces `datos`, `banco2` y `BancoPreguntas`. Con
`BANCOS_EXPORTAR=1` exporta además todas sus preguntas (en PDF, HTML, Word y Moodle, y con `SONDAS_PDFLATEX=1` en
LaTeX compilado) y busca cada texto en lo exportado; tarda, por eso no se hace siempre. Para no compilarlas:
`cmake -S . -B build -DPRUEBAS=OFF`.

Para buscar errores de memoria y comportamiento indefinido, se compilan en otra carpeta con los detectores de GCC y
Clang (AddressSanitizer y UndefinedBehaviorSanitizer) y se pasan igual:

```sh
cmake -S . -B build-sanitizadores -DSANITIZADORES=ON -DCMAKE_BUILD_TYPE=Debug
cmake --build build-sanitizadores -j
ASAN_OPTIONS=detect_leaks=0 ctest --test-dir build-sanitizadores --output-on-failure
```

Ver `docs/revision_errores.md` (lo que se ha buscado y encontrado).

Las de los bancos en un servidor (`prueba_servidor`) necesitan un PostgreSQL y el driver de Qt (`libqt6sql6-psql`);
sin la variable `PRUEBAS_POSTGRESQL` se saltan, salvo las que no lo necesitan. Con un PostgreSQL de prueba en Docker
(el usuario tiene que poder crear bases de datos: cada prueba crea la suya y la borra al acabar):

```sh
docker run -d --name pg-pruebas -e POSTGRES_USER=pruebas -e POSTGRES_PASSWORD=pruebas -p 127.0.0.1:55432:5432 postgres:17
PRUEBAS_POSTGRESQL='postgresql://pruebas@127.0.0.1:55432/pruebas?sslmode=disable' PGPASSWORD=pruebas \
    ctest --test-dir build --output-on-failure
```

Con la variable puesta, que falte el driver es un fallo, no un motivo para saltarlas.

## Uso

*Ayuda → Manual de uso* (o **F1**) abre el manual del programa por el apartado de la ventana en la que se está; los
diálogos tienen además un botón «Ayuda». El manual es `recursos/ayuda.html` (y `recursos/ayuda_en.html` en inglés) y
va dentro del ejecutable: si cambia lo que se ve o se hace en el programa, hay que actualizar los dos.

**Generar examen**
- Los recuadros del panel izquierdo se pliegan, con un resumen de lo elegido en la cabecera, y cómo se dejan se
  recuerda: «Puntuación» y «Opciones» vienen plegados; «Convocatoria», «Exámenes» y «Preguntas por tema», desplegados.
  El campo de las instrucciones es tan alto como su texto (de 3 a 8 líneas), también al ampliar el panel.
- Asignatura: va en la cabecera, en el pie de cada página y en el título de la ventana. Es la del banco abierto; si se cambia en la ventana, se
  guarda en el banco. Al crear un banco nuevo se pide.
- Idioma de los exámenes (castellano o inglés): el de lo que pone el programa en los exámenes y en Moodle. Va con el
  banco, como la asignatura (ver «Idiomas»).
- Convocatoria (Febrero, Junio, Septiembre…) y año: van en la cabecera («Junio 2026»), en el pie de cada página
  y en el nombre de los ficheros. Al abrir el programa se propone la próxima convocatoria según la fecha: la primera
  de febrero, junio y septiembre cuyo mes aún no ha llegado (el 27 de octubre de 2026, Febrero 2027).
- Cabecera y pie de página: dos casillas para cada uno, «Asignatura» y «Convocatoria y año», marcadas salvo que se
  desmarquen y guardadas en cada banco, deciden si la asignatura y la convocatoria van arriba (en la cabecera de cada
  examen y de la hoja de soluciones) y abajo (en el pie de cada página, en el PDF, el LaTeX y el Word). Sin nada
  arriba, el examen empieza por el recuadro de las instrucciones. Una tercera casilla de la cabecera, «Versión»
  (desmarcada al principio), pone «Versión B» arriba a la derecha en los exámenes con varias versiones.
- Lista de exámenes de la convocatoria (Nacional Original, Nacional Reserva…) con casillas: se genera un examen
  por cada nombre marcado, en el orden de la lista. La lista se mantiene de un año a otro; los nombres se
  añaden, se quitan, se cambian (doble clic) y se ordenan (arrastrando, o con Subir y Bajar); cada banco tiene la
  suya. Los botones tienen atajo: Añadir (Alt+D), Quitar (Alt+Q), Todos (Alt+T), Ninguno (Alt+N), Subir (Alt+S) y
  Bajar (Alt+B). El pie de cada página lleva la asignatura, el nombre del examen, la convocatoria y el año:
  «Asignatura · Nacional Original · Junio 2026: 1 / 2».
- Versiones de los exámenes (de 1 a 26, las mismas para todos los de la lista, numeradas «A, B, C…» o «1, 2,
  3…»; las versiones anteriores las guardaban de cada examen, y se toman las del que tenía más): cada versión es un
  examen más («Nacional Original A», «… B»), con las mismas preguntas y siempre por temas.
  La A sale como el examen sin versiones; las demás, con las preguntas de cada tema en otro orden y las opciones
  barajadas. Con «Orden aleatorio», también la A se desordena dentro de cada tema y baraja las opciones. Las versiones
  de un examen no cuentan entre sí para «No repetir preguntas entre exámenes»; al cambiar una pregunta de una
  versión, se cambia en todas. En el historial, cada examen registrado guarda su versión (columna `version`, desde la
  versión 3 del esquema). Si se piden más versiones cuando los exámenes ya están generados (o cargados del
  historial), el recuadro de avisos ofrece añadírselas sin volver a generarlos («Añadir las que faltan»): cada uno pasa
  a ser su A tal cual, también con «Orden aleatorio», y las demás salen de ella como al generar
  (`Generador::anadirVersiones`).
  Se deshace como un cambio de pregunta.
- Número de preguntas de cada tema. Junto a cada tema se ve cuántas preguntas distintas hay. Los botones de reparto
  son los del banco («Repartos guardados:»; por ejemplo, T1–T4, T5–T8 y T1–T8: 3-2-3-2 / 2-3-2-3), y el del reparto
  que hay puesto se ve pulsado; «Poner a 0» pone todos los temas a 0;
  «Guardar reparto…» guarda los números de ese momento como un reparto nuevo, con nombre, y con el botón derecho
  sobre uno se sustituye o se quita. Cada banco recuerda su último reparto usado; la primera vez se propone el primero
  de sus repartos. (Las versiones anteriores guardaban el último reparto en la configuración: pasa al primer banco
  que se abre.)
- Puntuación: sobre 10 puntos, cada fallo resta el 30 % de un acierto (+1/−0,30 con 10 preguntas, +0,50/−0,15
  con 20), el 33,3 % (lo justo para que contestar al azar dé 0 de media: +1/−0,33 y +0,50/−0,17) o nada; o
  personalizada, con los puntos que se escriban. (Las versiones anteriores tenían la casilla «Automática»: marcada,
  es la del 30 %; sin marcar, la personalizada.) Va en una línea dentro del recuadro de las instrucciones:
  «Respuesta correcta: +0,50 puntos · incorrecta: −0,15 puntos · en blanco: 0 puntos».
- *Exportar…* (también *Exámenes → Exportar los exámenes…*, Ctrl+E) abre un diálogo donde se elige todo de una vez:
  los formatos (PDF, Word .docx, HTML editable en Word/LibreOffice y LaTeX, uno o varios), los enunciados y las
  soluciones (uno de los dos o los dos, cada uno en su carpeta, que se recuerda en cada banco) y los exámenes, cada
  uno en su fichero (por defecto `2026-Junio-Nacional-Original.pdf`…, con el nombre que se quiera, sin extensión) y,
  si se marca, «Todos los exámenes en un fichero». Las soluciones se llaman como los enunciados con «-soluciones» al
  final (`2026-Junio-Nacional-Original-soluciones.pdf`…), así que caben en la misma carpeta sin pisarse; empiezan por
  la hoja de soluciones (tabla de estructura por temas como la de las instrucciones y, de cada examen, la plantilla
  de corrección, «1 C», «2 A»…, con el código y la referencia de cada pregunta) y siguen los exámenes con la
  respuesta correcta en verde y, debajo de cada pregunta, su explicación y su referencia, si las tiene. Al terminar,
  el botón «Abrir la carpeta» de la barra de estado abre la carpeta de los ficheros (con dos, la que las contiene).
  Las palabras de los nombres van separadas por guiones.
  También se puede imprimir o hacer el examen en pantalla y corregirlo («Practicar este examen…», también en el
  menú *Exámenes*): se elige la duración (se recuerda de una vez a otra) y el reloj empieza a contar al pulsar
  «Empezar».
- Una pregunta que no convenza se cambia por otra sin volver a generar: botón derecho sobre ella en la vista («Cambiar
  la pregunta N por otra del tema T») o su número en «Pregunta» y «Cambiar por otra». La nueva es del mismo tema, va
  en el mismo sitio y, si se barajan las opciones, con la correcta en la misma letra (o en una de las que menos salen
  si la quitada no se barajaba y su letra es de las que más), así que el resto de los exámenes no cambia; se elige con las reglas de la generación, y las ya quitadas de ese examen no vuelven mientras queden
  otras. «Deshacer el cambio» (o *Editar → Deshacer el cambio de pregunta*, Ctrl+Z) los deshace del último al
  primero. Después, la semilla ya no reproduce los exámenes.
- Una pregunta del examen se corrige sin salir de él: botón derecho sobre ella («Editar la pregunta N (código)…») o
  su número en «Pregunta» y «Editar…». Se abre el editor con la pregunta del banco; lo guardado queda en el banco y se
  ve en todos los exámenes en que está, en el mismo sitio y con las opciones en el mismo orden (si cambia la correcta
  y estaban barajadas, la nueva va a la letra de la anterior). Lo que se edita en la pestaña del banco no llega a los
  exámenes ya generados, como no llega a los registrados en el historial.
- Una pregunta con imagen lleva las opciones una debajo de otra y la imagen a su derecha si, al lado de la imagen,
  cada opción cabe en una línea y así no ocupa más; si no, la imagen va bajo el enunciado y las opciones debajo. Igual
  en la vista, el PDF, el HTML, el LaTeX y el Word; con letra grande, la imagen siempre debajo.
- Con la opción «Ajustar a una página por cada 10 preguntas» (marcada salvo que se desmarque, y guardada en cada
  banco), cada examen cabe en una página por cada 10 preguntas (un examen de 10 preguntas, en un folio). Si con la
  maqueta normal no cabe, el programa la compacta por niveles: opciones en dos columnas (a c / b d) cuando
  así ocupan menos líneas, menos separación entre preguntas y letra algo menor (hasta 9 pt). El nivel usado
  se indica junto a la semilla y vale para todos los exámenes de la convocatoria, la vista previa y las
  exportaciones; si ni así cabe, se avisa. Sin marcar, los exámenes van con la maqueta normal y ocupan las
  páginas que necesiten.
- «Letra grande», junto a «Mostrar soluciones», es la versión adaptada para estudiantes con discapacidad
  visual, lo contrario de la maqueta compacta: letra de 16 pt (también la cabecera y las instrucciones), los
  enunciados en negrita sin cursiva, una opción por línea, más separación entre preguntas e imágenes más
  grandes, sin límite de páginas. Vale para la
  vista, la impresión y las exportaciones, y los ficheros llevan `-letra-grande` en el nombre
  (`2026-Junio-letra-grande-Nacional-Original.pdf`) para no pisar los normales.
- La vista del examen se amplía y se reduce como un navegador: Ctrl + rueda del ratón, Ctrl++ y Ctrl+-, y Ctrl+0
  para el tamaño normal (también en el menú del botón derecho). Solo cambia la pantalla, no la impresión ni las
  exportaciones, y el tamaño se recuerda de una vez a otra. Igual se amplían, cada uno con su tamaño, el panel de la
  izquierda y el banco de preguntas (la lista y la ficha): las teclas actúan sobre aquello en lo que está el puntero.
- En LaTeX se guarda `.tex` para pdflatex (y las imágenes en una carpeta `<nombre>-imagenes` al
  lado). El de las soluciones incluye también la hoja de soluciones y las
  soluciones marcadas, con la explicación y la referencia de cada pregunta. Hay que compilarlo dos veces para que salga el «página / total» del pie:
  `pdflatex examen.tex && pdflatex examen.tex`.
- En Word se guarda `.docx` (Office Open XML, para Word o LibreOffice) con la misma maqueta que el PDF y las
  imágenes dentro: cada examen en su sección, que empieza en página nueva y tiene su pie «…: página / total» (el total
  es la página de un marcador al final de la sección, que entienden Word y LibreOffice), y las preguntas sin partirse
  entre dos páginas. Lo escribe `src/docx.cpp`, sin bibliotecas externas: el ZIP lo hace `src/zip.cpp` con la zlib
  de Qt.
- La semilla permite volver a generar exactamente los mismos exámenes, siempre que no hayan cambiado ni el banco
  ni el historial. Mientras esté escrita, salen siempre los mismos: el campo se ve en amarillo, la línea gris dice
  «fija» y al generar se avisa; se borra con la cruz del campo. Para recuperar los de una convocatoria pasada, mejor el historial.
  No va en los exámenes que leen los estudiantes, pero sí en la hoja de soluciones (bajo «Soluciones») y en las
  propiedades de los ficheros exportados: en el PDF, como programa que lo creó; en el Word, en los comentarios; en el
  HTML, en la etiqueta `generator`; y en el LaTeX, en un comentario de la primera línea y en el asunto del PDF al
  compilarlo. Con preguntas cambiadas a mano, se añade «(con preguntas cambiadas a mano)», también al cargarlos del
  historial si se registraron así.
- *Registrar convocatoria…* (también en *Exámenes → Registrar la convocatoria…*) guarda en el historial (dentro de la
  base de datos) los exámenes generados, con una copia de sus preguntas tal como salieron y el orden de las opciones. Si ya había exámenes registrados con el
  mismo nombre, convocatoria y año, se sustituyen. Mientras los exámenes estén exportados (o impresos) y sin
  registrar, el botón se ve en amarillo y, antes de perderlos (al generar otros, cargar del historial, abrir otro
  banco o salir), se pregunta si registrarlos. En *Exámenes → Historial de convocatorias* se puede cargar una
  convocatoria (o un solo examen) en la ventana para verla, exportarla, imprimirla o practicarla tal como salió,
  aunque después se hayan corregido sus preguntas, o eliminarla del historial. La ficha de cada pregunta, en el
  banco, dice en qué exámenes registrados ha salido.
- *Exámenes → Registrar exámenes anteriores…* registra en el historial las convocatorias hechas fuera del programa,
  para que sus preguntas también se eviten: se eligen los PDF de sus exámenes (con Qt PDF) o se pega su texto, el
  programa separa las preguntas («1.-», «a)»…), reconoce cada una en el banco con el índice de parecidas (y el orden
  de sus opciones), propone la convocatoria y el nombre de cada examen a partir del fichero
  (`2026_02_05_ae_original_ex_fi.pdf` → «América Este Original», Febrero 2026) y enseña las dudosas para corregir su
  código. Con los once exámenes de febrero de 2026 reconoce las 110 preguntas sin dudas. Mientras el historial esté
  vacío, al generar se avisa de que no se evitan las convocatorias anteriores.

**Reglas al elegir preguntas**
- Las variantes de una misma pregunta (3a, 3b…) nunca salen juntas en un examen; tampoco las
  pseudorrepetidas entre temas (T3-5 ≈ T1-7, T3-11 ≈ T2-4).
- Opcionalmente, no se repiten preguntas entre los exámenes de la convocatoria (si no hay
  suficientes, se avisa).
- Opcionalmente, se dejan para el final las preguntas que ya han salido, con sus variantes y pseudorrepetidas:
  primero se eligen las nunca usadas, luego las marcadas «old» (si se marca la opción) y por último las de las
  últimas N convocatorias registradas, de la más antigua a la más reciente; las de convocatorias anteriores a esas N
  cuentan como nunca usadas (con N = 99, se evitan todas). Si no hay bastantes, se avisa. Las
  convocatorias se ordenan por año y por mes (si se llaman como un mes: Febrero, Junio…).
- Si se marca «Barajar las opciones», en cada examen la correcta sale en a), b), c) y d) por igual (como mucho,
  una de diferencia) y, si se puede, nunca tres veces seguidas en la misma letra. Las preguntas con opciones que
  se refieren a otras («Todas las anteriores», «a y b»…) no se barajan. Sin barajar, la correcta queda donde está
  en el banco, y si en algún examen una letra sale bastante más de lo que le toca (5 de 10, por ejemplo), se
  avisa. La ventana y la hoja de soluciones muestran cuántas veces es correcta cada letra.
- Las preguntas que ya han salido en algún examen registrado (de cualquier convocatoria) y las marcadas «old» llevan
  siempre las opciones barajadas, aunque no se marque «Barajar las opciones», con la correcta en una letra en que no
  estuvo (si estuvo en todas, en otra que la última vez; de las «old», en otra que en el banco). Si una no se puede
  barajar y su correcta va donde ya estuvo, se avisa.
- Las preguntas anuladas u obsoletas no salen nunca. Las marcadas para revisar se pueden excluir.
- Con «Solo preguntas verificadas por humanos» (desmarcada al principio, y guardada en cada banco), solo salen las que
  ha revisado alguien. Los números pedidos de cada tema se recortan a los que hay y vuelven al desmarcarla.
- Por defecto las preguntas se ordenan por tema y número, como en los exámenes oficiales.

**Verificación por personas**: las preguntas pueden estar redactadas por una IA y alguien tiene que revisarlas. Cada
una tiene la casilla «Verificada por humanos» y una casilla por cada verificador del banco (quiénes la han revisado),
en el editor y en el diálogo *Verificar…* de la pestaña del banco (las de la lista, desde la elegida) y de la del
examen (las del examen, desde la de «Pregunta», o con el botón derecho sobre una). Para hacer los menos clics, al
marcar «Verificada por humanos» se marcan los que verificaron la anterior, y «Verificada, siguiente» (Intro) la marca
así y pasa a la siguiente; al marcar a una persona, la pregunta queda verificada. Con el botón derecho sobre la lista
del banco, *Marcar como verificadas las N preguntas de la lista…* las marca todas de una vez. Los verificadores se
añaden, se renombran y se quitan en *Editar → Verificadores…* (al quitar a alguien, sus preguntas siguen verificadas).
En la vista del examen, tras el número de cada pregunta, una marca azul («✓ verificada: …») o naranja («● sin
verificar») que no sale al imprimir ni al exportar. En la lista del banco, la columna «Verificada» y los filtros
«Verificadas» y «Sin verificar». Va en la base de datos (tablas `verificadores` y `verificaciones` y la columna
`verificada`, desde la versión 2 del esquema) y en el JSON (`verificada` y `verificadores`, que escribe el programa).
Importar un JSON nunca quita la verificación de una pregunta que no ha cambiado lo que se ve de ella, aunque el JSON la
dé por no verificada (puede ser de antes de verificarla), y le suma las personas del JSON; si ha cambiado, se queda con
la del JSON o sin verificar. *Archivo → Importar las verificaciones (JSON)…* solo añade las verificaciones de un JSON
(de otra copia del banco, en otro ordenador) a las preguntas iguales, sin cambiar nada más. Antes de importar un JSON
se guarda una copia de seguridad de la base de datos en `copias/`.

**Banco de preguntas**: buscar (sin distinguir tildes ni mayúsculas), filtrar, crear, editar, duplicar como variante
y eliminar preguntas. El editor tiene «Guardar y siguiente» (la siguiente de la tabla, con su filtro y su orden) y, al
crear, «Guardar y nueva» (otra en el mismo tema), para repasar o escribir varias seguidas;
menú *Editar → Temas* para añadir o renombrar temas y elegir la forma de la referencia al libro de cada uno (depende
de su autor). En el enunciado se puede escribir código entre
líneas ```` ``` ```` (sale en un recuadro gris, en letra de ancho fijo, en la vista, las exportaciones y Moodle) y
filas de tabla como `| celda | celda |`; también se puede añadir una imagen. La línea que abre el código puede decir
su lenguaje, para que salga resaltado, y `numerado`, para que lleve números de línea: ```` ```java ````,
```` ```xml numerado ````. Los lenguajes son c, dtd, html, idl (el de CORBA), java, json, python, sql, xml (también xsd,
xsl, xslt, wsdl y soap) y yaml (o yml); `src/resaltado.h` los resalta en la vista, el PDF, el HTML y Moodle, y en LaTeX lo hace el
paquete listings, con los mismos colores.

Al editar una pregunta, bajo la vista previa se avisa de las pautas de redacción que no cumple: enunciado
acabado en dos puntos (o en «?:» si es una pregunta) y de no más de unos 180 caracteres, negaciones en
mayúsculas, opciones con mayúscula y punto final, opciones del tipo «Todas las anteriores», opciones repetidas,
correcta mucho más larga que las demás, comillas (tipográficas en el texto, rectas en el código) y forma de la
referencia al libro que pide el tema («Véase la página N…» o «Pág. N libro…», o cualquiera). Son avisos: al guardar se pide confirmación, pero se puede guardar igual. Al cancelar (o con Esc, o cerrando la
ventana) con cambios sin guardar, se pregunta antes de descartarlos.
*Editar → Revisar el estilo del banco…* revisa todas las preguntas del banco abierto: lista los avisos (todos o
solo los del enunciado, las opciones o la referencia), abre cada pregunta para corregirla (con «Guardar y siguiente
con avisos», una tras otra) y guarda el informe
en un fichero de texto, solo con los códigos de las preguntas y los avisos.

*Archivo → Exportar a Moodle (XML)…* guarda las preguntas activas del banco como cuestionario en formato
«Moodle XML», para que los estudiantes practiquen en el curso virtual: una categoría por tema dentro de la de la
asignatura (`<asignatura>/Tema 1: …`), cada pregunta de opción múltiple con una sola respuesta, la referencia al libro y la
explicación como realimentación general, las imágenes incrustadas y, si se marca, las respuestas erróneas
restando el 30 % de la pregunta, como en el examen. Las opciones se barajan en Moodle salvo en las preguntas con
opciones del tipo «Todas las anteriores»; las anuladas y obsoletas no se exportan, y las marcadas para revisar
se pueden excluir. En Moodle se importa desde *Banco de preguntas → Importar*. No hace falta el formato GIFT: el
XML admite imágenes, categorías y realimentación, y GIFT no.

El editor muestra también las preguntas del banco más parecidas a la que se escribe (de otros números; las
variantes de la misma no cuentan). Al guardar una pregunta nueva con un número que no existe, si se parece mucho
a otras, las enseña con su ficha para compararlas y propone guardarla como la siguiente variante de una de ellas
(si es del mismo tema) o enlazarla como pseudorrepetida (si es de otro), para que nunca salgan juntas en un
examen. El parecido compara trozos de palabras del enunciado y de las opciones; con los dos bancos, la variante
de una pregunta sale entre las tres más parecidas en ocho de cada diez casos. *Duplicar como variante* y las
variantes nuevas toman la siguiente letra libre (si la pregunta existente no tiene letra, cuenta como la «a»).

## Un banco en un servidor

Además de en un fichero SQLite, un banco puede estar en un servidor PostgreSQL (*Archivo → Conectarse a un banco en un
servidor…*), para que el equipo docente trabaje en él a la vez, cada persona desde su ordenador: lo que cambia una lo
ven las demás en unos segundos. Trabajar con ficheros sigue igual. Cómo preparar el servidor (la máquina, la base de
datos, los usuarios, el cifrado y las copias): `docs/servidor_postgresql.md`. Lo que ve cada persona: el apartado «Un
banco en un servidor, para varias personas» del manual.

- `BaseDatos` trabaja igual con los dos (`BaseDatos::abrir()` recibe una ruta o una dirección
  `postgresql://usuario@servidor:puerto/base?sslmode=…`, que es lo que se guarda como último banco abierto): las
  mismas tablas, creadas por el programa la primera vez que se conecta a una base de datos vacía, y puestas al día por
  la primera versión nueva que se conecte (con la versión del esquema en `ajustes.version_esquema`, en lugar del
  `PRAGMA user_version` de SQLite). La conexión con el servidor la describe `Conexion` (`src/servidor.h`).
- Concurrencia optimista: cada pregunta tiene una revisión (`preguntas.revision`, desde la versión 6 del esquema, también
  en SQLite) que sube con cada cambio. Guardar una pregunta o su verificación comprueba que sigue en la revisión que
  se leyó; si no, no guarda nada y `BaseDatos::conflicto()` lo dice. Entonces el editor dice qué ha cambiado y deja
  guardar la propia de todas formas, seguir editando o quedarse con la de la otra persona, y el diálogo de verificar
  enseña la pregunta como está ahora.
- Avisos de cambios: unos disparadores hacen `NOTIFY generador_examenes` con cada cambio, y la ventana, que escucha el
  canal (`BaseDatos::avisarDeCambios()`), recarga el banco (juntando los avisos seguidos, y cuando no hay ningún diálogo
  abierto).
- Si se corta la conexión, `BaseDatos` vuelve a conectarse una vez antes de dar por fallida una orden (no a mitad de
  una transacción).
- Lo que es de cada persona va en la configuración de cada ordenador y no en el banco: el último reparto, los últimos
  verificadores marcados, el JSON enlazado y si se mantiene al día, en `bancosEnServidores/<servidor:puerto/base>/…`, y
  las carpetas de las exportaciones, las de la configuración (las de la ventana). Las demás opciones del banco se guardan mezclando:
  cada ventana escribe solo las que ha cambiado desde que las leyó.
- `BaseDatos::copiarEn()` copia un banco entero en otro vacío (de un fichero al servidor, del servidor a un fichero):
  así se pasa un banco al servidor la primera vez, se guarda una copia en un fichero (*Archivo → Guardar una copia del
  banco en un fichero…*) y se hace la copia de seguridad de antes de importar un JSON, en la carpeta de datos del
  programa (`BaseDatos::carpetaCopiasServidor()`).
- Las contraseñas no las guarda el programa: o se escriben al conectarse o se recuerdan en el fichero de contraseñas de
  PostgreSQL (`~/.pgpass`, `%APPDATA%\postgresql\pgpass.conf`), que libpq lee solo.
- El controlador es el complemento QPSQL de Qt, que necesita libpq. `GeneradorExamenes --postgresql` dice si lo carga
  (sale con 0 si sí). El paquete de Linux lleva el complemento y libpq (con su OpenLDAP y su SASL; OpenSSL y GnuTLS
  son las del sistema), y su prueba en cada distribución comprueba que se carga. El de Windows lleva el complemento (lo
  copia `windeployqt`) y libpq con sus DLL, de la carpeta bin de un PostgreSQL instalado (`-DLIBPQ_DIR=…`; por
  omisión, la de la variable `PGBIN`, que tienen las máquinas de GitHub), con sus licencias (`cmake/libpq_windows.cmake`,
  `licencias/windows`); la biblioteca de Visual C++ que usa libpq se deja a Windows, y el flujo de GitHub comprueba que
  el programa del paquete carga el controlador. El de macOS no lo lleva (necesitaría una libpq universal y no hay un Mac
  para probarlo): allí el diálogo de conexión dice que falta.

## Idiomas

Hay dos idiomas, independientes (ver `src/idioma.h`):

- **El de la interfaz** (menús, diálogos, avisos y el manual), que cada usuario elige en *Editar → Idioma* y se
  guarda en su configuración; por defecto, el del sistema si hay traducción y, si no, el castellano. Se aplica al
  volver a abrir el programa.
- **El de los exámenes** (instrucciones propuestas, puntuación, soluciones, meses de las convocatorias, babel en
  LaTeX, realimentación y categorías de Moodle), que va con cada banco (`BaseDatos::idioma()`, en sus ajustes y en
  su JSON) y se elige en la ventana, en «Idioma de los exámenes». Decide también qué pautas de estilo se comprueban:
  las de la guía de redacción son del castellano.

Los textos del código están en castellano, que es el idioma de origen, dentro de `tr()` (o
`QCoreApplication::translate()` fuera de las clases). Los de los exámenes van en el contexto «Examen» y se
traducen con el idioma del banco: `Idioma::examen(idioma, QT_TRANSLATE_NOOP("Examen", "…"))`. Cada idioma más es
un `traducciones/GeneradorExamenes_<código>.ts` de Qt Linguist, que al compilar se convierte en `.qm` dentro del
programa. Al añadir o cambiar textos:

```sh
cmake --build build --target update_translations   # pone los textos nuevos en los .ts
linguist traducciones/GeneradorExamenes_en.ts      # traducirlos (o editando el .ts a mano)
```

La prueba `idiomas` falla si queda alguno sin traducir. Para añadir un idioma: su código en
`Idioma::disponibles()`, su `.ts` en `TS_FILES` de `CMakeLists.txt` (y `update_translations`), su manual
`recursos/ayuda_<código>.html` (con las mismas anclas que `ayuda.html`) y, para el LaTeX, su opción de babel en
`Maquetador::examenesLatex()`.

## Escribir un JSON de preguntas

Las preguntas se pueden escribir en un JSON con un editor de textos e importarlas con *Archivo → Importar
preguntas (JSON)…*. El formato está en la ayuda (apartado «Formato del JSON») y en el esquema JSON
`recursos/banco.schema.json`: con su dirección en el campo `$schema` (la llevan los JSON que exporta el programa y
los de ejemplo), editores como VS Code avisan de los errores y completan los campos mientras se escribe.
*Archivo → Guardar un JSON de ejemplo…* guarda `recursos/ejemplo_banco.json` (o `ejemplo_banco_en.json`, con la
interfaz en inglés), con preguntas inventadas que usan todo el formato.

Para escribirlas, o pedírselas a un asistente como Claude, está la guía
[Redactar preguntas para el generador de exámenes](docs/redactar_preguntas.md): el formato, cómo se escribe el código
y las reglas que se comprueban. A un asistente basta con darle su dirección:
<https://raw.githubusercontent.com/ManuelAriasCalleja/GeneradorExamenes/main/docs/redactar_preguntas.md>.

Antes de importar, el programa comprueba el JSON (`src/comprobadorjson.h`) y dice todos los problemas a la vez, con
su línea, su columna y la pregunta: con errores no importa. También se comprueba con *Archivo → Comprobar un JSON…*
o sin abrir el programa:

```sh
./build/GeneradorExamenes --comprobar preguntas.json   # «preguntas.json:12:5: error: tema 3, pregunta 12b: …»; sale con 1 si hay errores
```

Si cambia el formato, hay que cambiar a la vez el comprobador, el esquema (la prueba `comprobador` compara sus
campos), los ejemplos, la ayuda y la guía `docs/redactar_preguntas.md`.

## Ficheros

| Ruta | Contenido |
|---|---|
| `PENDIENTE.md` | Mejoras aceptadas que quedan por hacer. |
| `compilar.sh`, `compilar.bat`, `compilar.ps1` | Compilan, pasan las pruebas e instalan el programa (Linux y Windows). |
| `.github/workflows/windows.yml` | Prepara en GitHub los paquetes de Windows y macOS (se lanza a mano o con una etiqueta `v*`). |
| `cmake/paquete_macos.cmake` | Prepara el `.dmg` de macOS (objetivo `paquete`). |
| `empaquetado/linux/` | Prepara y prueba el paquete de Linux (`generar.sh`, con Docker): la imagen en la que se compila, lo que se añade al paquete (el lanzador, `instalar.sh` y el `LEEME.txt`) y la prueba en cada distribución. |
| `licencias/` | Avisos y textos de las licencias que van en la carpeta `licencias` de los paquetes: Qt, con la LGPL v3 (`LEEME.txt.in`, al que CMake pone la versión de Qt). En `licencias/windows`, las de libpq y sus DLL, que lleva el paquete de Windows (ver «Un banco en un servidor»). |
| `cmake/compilacion.cmake` | Apunta al compilar la fecha, la hora y el commit de git, que dice el diálogo *Ayuda → Acerca de* junto a la versión. Solo se actualizan cuando se recompila algo del programa. |
| `herramientas/importar_docx.py` | Convierte el .docx de preguntas en el JSON. |
| `traducciones/` | Traducciones de la interfaz y de los textos de los exámenes (Qt Linguist), una por idioma. |
| `herramientas/instalar_lanzador.sh` | Instala (o quita) el lanzador del programa en el menú del escritorio de Linux. |
| `herramientas/contar_lineas.py`, `herramientas/contar_lineas.sh` | Cuenta las líneas de código del programa y de las pruebas, sin las líneas en blanco ni los comentarios (`-f`: de cada fichero). El `.sh` es para Linux y no necesita Python; el `.py`, para donde lo haya. Dan lo mismo. |
| `docs/servidor_postgresql.md` | Cómo preparar un banco en un servidor PostgreSQL para que trabaje en él un equipo: la máquina, la base de datos, los usuarios, las conexiones, el cifrado y las copias. |
| `docs/redactar_preguntas.md` | Guía para escribir preguntas, o pedírselas a Claude: el formato del JSON, el código con su lenguaje y números de línea, y las reglas que se comprueban. |
| `recursos/` | Manual de uso (`ayuda.html`, el de *Ayuda → Manual de uso*, y `ayuda_en.html` en inglés), esquema JSON del formato de las preguntas (`banco.schema.json`) y JSON de ejemplo (`ejemplo_banco.json`, `ejemplo_banco_en.json`), foto del autor para el diálogo *Ayuda → Acerca de* e icono de la aplicación (`icono.svg`, y `icono_pequeno.svg` para 16 y 24 píxeles). Los PNG de `recursos/icono/` y el `icono.ico` del ejecutable de Windows se generan con `recursos/generar_iconos.sh`. `GeneradorExamenes.desktop.in` es el lanzador del menú del escritorio de Linux. `LEEME_windows.txt` va en el paquete de Windows. |
| `src/` | Código fuente del programa. |
| `tests/` | Pruebas automáticas, con datos inventados. |

## Bancos de preguntas

El repositorio se publica en Internet y no puede contener preguntas de ningún banco. Los bancos están fuera,
en el directorio de la asignatura, y se copian aparte de un ordenador a otro:

| Carpeta | Contenido |
|---|---|
| `datos/` | El banco del equipo docente (ver11): `preguntas.db` (base de datos SQLite, con el historial de convocatorias), `preguntas_fi.json` (las preguntas extraídas del .docx), `imagenes/` (diagramas) y `copias/` (copias de seguridad de la base de datos que hace el programa antes de importar un JSON). |
| `datos/banco2/` | **Banco 2**: propuesta de 1500 preguntas nuevas, separada del banco actual y pendiente de revisión del equipo docente (base de datos propia, .docx para revisar e informes). Ver su `LEEME.md`. |

`datos` y `banco2` son enlaces locales (fuera de git) a esas carpetas, para llegar a los bancos desde el proyecto:
`ln -s "<directorio de la asignatura>/datos" datos` y `ln -s "<directorio de la asignatura>/datos/banco2" banco2`.
El `.gitignore` excluye además los `.db`, `.docx`, los JSON
de preguntas, los exámenes exportados y los cuestionarios de Moodle (`.xml`), por si alguno se guarda dentro del
proyecto.

## Actualizar desde una nueva versión del .docx

```sh
python3 herramientas/importar_docx.py FI_preguntas_..._ver12.docx datos/preguntas_fi.json \
        --imagenes datos/imagenes
```

y en el programa *Archivo → Importar preguntas (JSON)…* (añadir/actualizar o reemplazar todo). El JSON del que
se importa todo el banco queda **enlazado** con él como su copia en texto: cuando la base de datos y ese JSON
dejan de coincidir (por ejemplo, tras corregir una pregunta en el programa), la barra de estado lo avisa y dice
en qué se diferencian (preguntas distintas, solo en uno de los dos, temas renombrados o con otra forma de la
referencia, otro nombre de la asignatura); pulsando el aviso, o con
*Archivo → Actualizar el JSON del banco…*, se sobrescribe el JSON con el contenido de la base de datos (la
primera vez, si no hay ninguno enlazado, pide cuál). Con *Archivo → Mantener el JSON del banco al día* marcado,
el programa lo reescribe él solo tras cada cambio del banco; nunca toca un JSON que ya no coincida con la base
de datos (por ejemplo, uno recién generado desde el .docx y aún sin importar), solo avisa. El enlace y esta
opción se guardan dentro de la base de datos, con la ruta del JSON relativa a ella. Antes de
importar un JSON (también al añadir o actualizar), el programa guarda una copia de seguridad de la base de datos en la carpeta `copias/` junto a
ella, con la fecha y la hora en el nombre (`copias/preguntas_2026-10-22_153045.db`), y al terminar dice dónde la
ha dejado; si la importación falla, la base de datos no cambia y la copia se quita. Para volver atrás, basta con
abrir esa copia (*Archivo → Abrir banco de preguntas…*) o copiarla sobre `preguntas.db`.
El script avisa de preguntas sin cuatro opciones o sin respuesta y de dibujos sin imagen. El JSON lleva el nombre de
la asignatura (`--asignatura`), que el programa solo toma si el banco aún no tiene; no dice la forma de la referencia
de cada tema, así que al importarlo cada tema conserva la que tenía.
Las etiquetas del documento se interpretan así: `old` → ya salió en exámenes; `ANULADA`/`OBSOLETA` → no
sale; `MEJORAR`, `REFINAR`, `DEFINIR …` → marcada para revisar; `PSEUDORREPETIDA … TEMA1 preg 7` → enlace
con T1-7.
