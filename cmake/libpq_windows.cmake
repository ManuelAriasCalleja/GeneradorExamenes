# Paquete de Windows (objetivo «paquete» de CMakeLists.txt): lo que necesita el controlador de PostgreSQL de Qt
# (qsqlpsql.dll, que copia windeployqt) para los bancos en un servidor. Copia libpq.dll de ORIGEN (la carpeta bin de un
# PostgreSQL instalado) y las DLL que usa que están en esa misma carpeta, y pone en licencias/terceros la licencia de
# cada una (las de licencias/windows). Las de Windows no se copian, ni las que ya están en el paquete (las del MinGW).
# Si una DLL no tiene licencia conocida, no se hace el paquete.
# Recibe ORIGEN, DESTINO (la carpeta del paquete), LICENCIAS (licencias/windows) y HERRAMIENTA y ORDEN (objdump o
# dumpbin, para leer de qué DLL depende cada una).

if(NOT EXISTS "${ORIGEN}/libpq.dll")
    message(WARNING "No se encuentra libpq.dll en «${ORIGEN}» (LIBPQ_DIR): el paquete irá sin el controlador de "
                    "PostgreSQL, y no se podrá conectar a bancos en servidores.")
    return()
endif()

set(CMAKE_GET_RUNTIME_DEPENDENCIES_PLATFORM "windows+pe")
set(CMAKE_GET_RUNTIME_DEPENDENCIES_TOOL "${HERRAMIENTA}")
set(CMAKE_GET_RUNTIME_DEPENDENCIES_COMMAND "${ORDEN}")
file(GET_RUNTIME_DEPENDENCIES
    LIBRARIES "${ORIGEN}/libpq.dll"
    DIRECTORIES "${ORIGEN}"
    PRE_EXCLUDE_REGEXES "^api-ms-" "^ext-ms-"
    RESOLVED_DEPENDENCIES_VAR resueltas
    UNRESOLVED_DEPENDENCIES_VAR sin_resolver)

# La licencia de cada biblioteca, por su nombre.
set(licencias
    "^libpq\\.dll$" PostgreSQL.txt
    "^lib(ssl|crypto)-[0-9].*\\.dll$" OpenSSL.txt
    "^libintl-[0-9]+\\.dll$" gettext-libintl.txt
    "^libiconv-[0-9]+\\.dll$" libiconv.txt
    "^zlib1?\\.dll$" zlib.txt)

file(TO_CMAKE_PATH "${ORIGEN}" origen)
string(TOLOWER "${origen}" origen)
set(copiar "${ORIGEN}/libpq.dll")
foreach(f IN LISTS resueltas)
    get_filename_component(carpeta "${f}" DIRECTORY)
    file(TO_CMAKE_PATH "${carpeta}" carpeta)
    string(TOLOWER "${carpeta}" carpeta)
    if(carpeta STREQUAL origen)
        list(APPEND copiar "${f}")
    endif()
endforeach()

foreach(f IN LISTS copiar)
    get_filename_component(nombre "${f}" NAME)
    string(TOLOWER "${nombre}" minusculas)
    if(EXISTS "${DESTINO}/${nombre}")
        continue()   # libwinpthread-1.dll, la del MinGW, con su licencia en terceros/mingw
    endif()
    if(minusculas MATCHES "^(vcruntime|msvcp|concrt|ucrtbase)")
        continue()   # la biblioteca de Visual C++, que es de Windows
    endif()
    set(licencia)
    set(i 0)
    list(LENGTH licencias n)
    while(i LESS n)
        list(GET licencias ${i} patron)
        math(EXPR j "${i} + 1")
        list(GET licencias ${j} fichero)
        if(minusculas MATCHES "${patron}")
            set(licencia "${fichero}")
            break()
        endif()
        math(EXPR i "${i} + 2")
    endwhile()
    if(NOT licencia)
        message(FATAL_ERROR "No se conoce la licencia de ${nombre}, que necesita libpq.dll: añádala a licencias/windows "
                            "y a cmake/libpq_windows.cmake.")
    endif()
    file(COPY "${f}" DESTINATION "${DESTINO}")
    file(COPY "${LICENCIAS}/${licencia}" DESTINATION "${DESTINO}/licencias/terceros")
    message(STATUS "Controlador de PostgreSQL: ${nombre} (${licencia})")
endforeach()
if(sin_resolver)
    message(STATUS "Dependencias de libpq.dll que se dejan a Windows: ${sin_resolver}")
endif()
