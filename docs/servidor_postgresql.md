# Un banco de preguntas en un servidor PostgreSQL

Para quien administra el servidor. Cómo preparar un banco de preguntas en PostgreSQL para que un equipo docente
trabaje en él a la vez, cada persona desde su ordenador (*Archivo → Conectarse a un banco en un servidor…*). Lo que
ve cada persona en el programa lo explica el manual de uso, en el apartado «Un banco en un servidor, para varias
personas».

## Qué hace falta

- **PostgreSQL 12 o posterior** (el programa se prueba con el 17). Puede ser un servidor que ya tenga la universidad:
  cada banco es una base de datos más.
- **Máquina**: el banco ocupa poco (unos pocos MB, con las imágenes) y cada programa abierto es una sola conexión, casi
  siempre parada. Para un equipo de hasta unas 20 personas basta una máquina virtual pequeña: 1 o 2 núcleos, 1 o 2 GB
  de memoria y 10 a 20 GB de disco (sobre todo para el sistema, los registros y las copias de seguridad). La
  configuración por defecto de PostgreSQL sirve (`max_connections = 100` es de sobra).
- **Red**: el puerto de PostgreSQL (5432) abierto para los ordenadores del equipo; mejor solo desde la red de la
  universidad (con su red privada, VPN, desde fuera) que desde todo Internet.

## Crear un banco

Un banco por asignatura, cada uno en su base de datos (los bancos no se mezclan). Para cada uno, un **rol de grupo**
que es dueño de la base de datos, sin poder entrar con él, y un **usuario por persona**, del grupo. Cada usuario entra
con el rol del grupo, así que todo lo que crea el programa (las tablas, la primera vez, y lo que añada una versión
posterior) es del grupo y cualquiera del equipo puede usarlo y ponerlo al día.

Como superusuario (`sudo -u postgres psql`), con los nombres que se quieran:

```sql
CREATE ROLE equipo_asignatura NOLOGIN;
CREATE DATABASE banco_asignatura OWNER equipo_asignatura;
REVOKE ALL ON DATABASE banco_asignatura FROM PUBLIC;   -- quien no es del grupo no puede ni conectarse
\c banco_asignatura
ALTER SCHEMA public OWNER TO equipo_asignatura;
```

Cada persona:

```sql
CREATE ROLE persona_uno LOGIN PASSWORD 'contraseña inicial' IN ROLE equipo_asignatura;
ALTER ROLE persona_uno IN DATABASE banco_asignatura SET role TO equipo_asignatura;
```

Cada uno puede cambiar luego su contraseña con `psql` (`\password`). Para quitar a alguien: `DROP ROLE persona_uno;`
(no es dueño de nada: lo que crea es del grupo). Los verificadores que salen en el programa son otra cosa: los nombres
que se marcan en cada pregunta, que se gestionan desde el programa.

La base de datos se deja **vacía**: la primera vez que alguien se conecta, el programa crea sus tablas y ofrece copiar
en ella el banco que tenía abierto (un fichero `.db`), con sus preguntas, su verificación, los verificadores, el
historial de convocatorias y sus opciones.

A cada persona hay que darle el servidor, el puerto, el nombre de la base de datos, su usuario y su contraseña, y decirle
qué poner en «Cifrado» (ver más abajo).

## Permitir las conexiones

En `pg_hba.conf`, las conexiones de los miembros del grupo (`+equipo_asignatura`) a su base de datos, desde la red
del equipo y con contraseña (`scram-sha-256`); con `hostssl`, solo cifradas:

```
# TYPE   DATABASE          USER                 ADDRESS        METHOD
hostssl  banco_asignatura  +equipo_asignatura   10.0.0.0/8     scram-sha-256
```

y, en `postgresql.conf`, `listen_addresses` con la dirección por la que se llega al servidor. Tras cambiarlos:
`SELECT pg_reload_conf();` (`listen_addresses` necesita reiniciar PostgreSQL).

## Cifrado

Con `ssl = on` en `postgresql.conf` y el certificado del servidor (`ssl_cert_file`, `ssl_key_file`), las conexiones van
cifradas. En el programa, «Cifrado»:

- **Si el servidor lo admite** (`sslmode=prefer`, el de siempre): cifra si el servidor puede.
- **Siempre** (`require`): no se conecta sin cifrar, pero no comprueba el certificado.
- **Siempre, comprobando el certificado del servidor** (`verify-full`): además, comprueba que el certificado es del
  servidor y está firmado por una autoridad de confianza, que hay que poner en cada ordenador
  (`~/.postgresql/root.crt` en Linux y macOS, `%APPDATA%\postgresql\root.crt` en Windows). Es lo más seguro si se llega
  al servidor desde fuera de la universidad.

## Copias de seguridad

El banco del servidor es de todo el equipo: hay que hacer copias. Por ejemplo, cada noche, con `cron`:

```sh
pg_dump -Fc banco_asignatura > /copias/banco_asignatura_$(date +%F).dump
```

guardando las de unos días. Se recupera con `pg_restore -d banco_asignatura --clean /copias/<copia>.dump`.

Además, cualquiera puede guardar desde el programa una copia de todo el banco en un fichero `.db` de su ordenador
(*Archivo → Guardar una copia del banco en un fichero…*), y antes de importar un JSON el programa guarda una así, en la
carpeta de datos del programa de ese ordenador.

## Lo que hace el programa en el servidor

- Las tablas son las mismas que las del fichero SQLite. La versión del esquema va en la tabla `ajustes`
  (`version_esquema`); al conectarse una versión más nueva del programa, las pone al día ella sola, con un bloqueo
  (`pg_advisory_xact_lock`) para que no lo hagan dos a la vez.
- Cada pregunta lleva una revisión (`preguntas.revision`), que sube con cada cambio: así, si dos personas cambian la
  misma pregunta a la vez, la segunda se entera al guardar y elige qué hacer, en lugar de pisar sin saberlo lo de la
  primera.
- Unos disparadores avisan de cada cambio (`NOTIFY generador_examenes`), y los programas conectados se ponen al día al
  recibir el aviso.
- Si se corta la conexión (un reinicio del servidor, la red), el programa vuelve a conectarse solo.
- Lo que es de cada persona (el último reparto, los últimos verificadores marcados, el JSON enlazado y las carpetas de
  las exportaciones) no va en el servidor, sino en la configuración del programa de cada ordenador.

## Para probarlo

Un PostgreSQL de prueba con Docker:

```sh
docker run -d --name pg-banco -e POSTGRES_PASSWORD=prueba -p 127.0.0.1:5432:5432 postgres:17
docker exec -it pg-banco psql -U postgres      # y crear el banco como arriba
```

y en el programa, servidor `127.0.0.1` y puerto 5432. Este servidor no tiene certificado: con «Cifrado: Si el
servidor lo admite», la conexión va sin cifrar.
