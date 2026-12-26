P4U2 Improvement Mod  v18
Para la versión de Steam de Persona 4 Arena Ultimax (no oficial)

== Lee esto primero ==
- El contrato de licencia (EULA) del juego prohíbe modificarlo. Este mod no está aprobado por ATLUS, SEGA ni
  Arc System Works. Usarlo o no es decisión tuya, bajo tu propia responsabilidad.
- Comprobado con el build ID 9549348 de Steam (64 bits). Si una actualización cambia la versión del juego, el mod se
  desactiva y lo avisa en pantalla.
- No se modifica ningún archivo del juego. El mod es una sola d3d9.dll en la carpeta del juego.

== Instalar, actualizar, quitar ==
1. Cierra el juego y extrae todo el zip.
2. Haz doble clic en install.bat. Encuentra la carpeta del juego por sí solo.
3. Inicia el juego. Si aparece un panel arriba a la izquierda, funciona.
Para actualizar, ejecuta el install.bat de la versión nueva (se conservan tus ajustes y paletas).
Desde la v18, el mod pregunta en el menú principal si quieres actualizar cuando sale una versión nueva. Solo si eliges
"Actualizar" descarga d3d9.dll de la página de GitHub y reemplaza el archivo (comprueba que sea igual al publicado; la
versión anterior queda en p4u2im_old.dll). Para ello consulta el número de versión en GitHub en cada inicio. Solo envía
una petición web normal, nunca tus ajustes ni registros. Para desactivarlo: TAB > "Actualización" > "Comprobar al iniciar".
Para quitarlo, ejecuta uninstall.bat. Te pregunta si quieres borrar también los ajustes y registros.
A mano: pon d3d9.dll junto a P4U2.exe. Para quitarlo, bórrala.

== Idioma ==
El mod usa el idioma de Windows. Para cambiarlo, pulsa TAB cuando quieras y usa "Idioma / Language" al final de la
lista. Hay japonés, inglés, chino simplificado, coreano, portugués y español.

== Teclas (cámbialas en [keys] de p4u2im.ini) ==
F1  Panel de información    F2  Hitboxes              F3  Medidor de frames
F4  Historial en línea y conexión                     F5  Daño
F6  Guardar estado          F7  Cargar estado         F8  Pausa
F9  Avanzar frame           F10 Recargar ajustes      F11 Acciones del muñeco
DELETE  Poner a cero el daño                          TAB  Herramientas
HOME  Cambiar personaje, color, escenario y música
Con mando o arcade stick, pausa el juego en Entrenamiento o en una repetición y pulsa SELECT (BACK) para abrir los
menús. Púlsalo otra vez para pasar de uno a otro.
Las herramientas (TAB) se abren en cualquier lugar, también en menús y combates, y muestran solo lo que funciona ahí.
Estas teclas no llegan al juego (por defecto el juego también usa TAB como START; cámbialo en [keys] si lo necesitas).

== Funciones ==
- Hitboxes, medidor de frames, ventaja, daño y reducción de combo (Entrenamiento, repeticiones, versus sin conexión)
- Cambiar personaje, color, Persona, gafas, escenario y música sin salir de Entrenamiento, con vista previa
- Acciones del muñeco: golpes al levantarse, tras bloquear y tras recibir un golpe, y Burst durante el hitstun
- Hitboxes: en TAB > "Hitboxes", pulsa Enter para mostrar u ocultar por separado hurtboxes, cajas de ataque, cajas de
  colisión, alcance de agarre, la cruz en los pies y cada lado (1P, 2P). También puedes cambiar el borde y la opacidad.
- Herramientas: pausa y avance de frame, estados guardados (4), guardar y editar grabaciones del muñeco, retroceder una
  repetición y tomar el control desde cualquier punto, ocultar la barra de vida, música, editor de colores, botones,
  V-Sync, reiniciar el juego
- Saltar la pantalla de versus con un botón (sin conexión)
- Evolución de tu grado, color y PSR en línea, además de ping y rollback durante los combates
- Empezar el entrenamiento desde el menú principal: pulsa HOME, elige personajes, escenario, música y el lado a
  controlar (1P o 2P) y empieza directamente. Recuerda la última configuración, así que basta con HOME y confirmar. La
  primera vez, entra una vez en Entrenamiento de la forma normal.
- La línea de reducción también muestra la tasa de combo de cada personaje, el tipo Sombra (90%) y al rival despierto
  (62.5%)
Las imágenes del menú HOME se crean con los archivos de tu propio juego la primera vez que lo abres.

== Paletas (archivos de color hechos por ti) ==
- La carpeta del juego tiene p4u2im_palettes, con una carpeta por personaje. Pon ahí los archivos .p4pl.
- Para usar una: TAB > Color > "Paleta" y elígela con izquierda/derecha. Se aplica al número de color
  actual.
- Para crear una: cambia los colores en la misma pantalla y elige "Exportar". Obtienes un solo archivo .p4pl que puedes
  compartir.
- También sirven los .hpl: nombre_00.hpl es el personaje, _01 la Persona, _02 a _07 los efectos.
- Los .cfpl de BBCF no sirven (personajes y orden de colores distintos).
- Fuera de un combate, elige antes el personaje y el número de color. Los colores también se
  ven en línea (solo en tu pantalla; "En línea" en la misma pantalla lo desactiva).

== Tu propia música ==
- TAB > "Añadir música" abre una ventana para elegir los archivos (.mp3, .m4a, .aac, .wav, .wma o .flac, varios a la vez).
- Se copian a la carpeta p4u2im_music y salen después de las canciones del juego en "Música". Donde se puede cambiar la
  música, empieza a sonar enseguida. También puedes poner archivos en esa carpeta y volver a abrir TAB. Para quitarlos,
  bórralos de ahí.
- Para combates en línea, usa "Música online".
- Hasta 20 minutos por canción. El volumen se ajusta al de la música del juego, se repiten desde el principio y les
  afecta el volumen de BGM del juego.
- Solo las oyes tú. Al rival no se le envía ni el archivo ni el nombre.

== En línea ==
En los combates en línea, el mod solo cambia los colores que ves y la música que oyes (y la duración de la pantalla versus, si
activas esa opción abajo). No toca el combate.
- Compartir: con un rival que tiene el mismo mod, se intercambian los colores y la "Música online" elegida en TAB. Si ambos
  eligieron, suena la del jugador 1. Las canciones que no tienes no suenan. En TAB puedes dejar solo colores o apagarlo.
- Para ello, el mod envía al rival un único mensaje corto que dice que usas el mod. Su ID de Steam solo sirve de dirección;
  los nombres e ID nunca se muestran ni se guardan. Con "Compartir" en No y "Pantalla versus" en Mostrar,
  no se envía nada.
- Pantalla versus (apagado por defecto, experimental): elige Saltar en TAB para saltarla automáticamente. Solo funciona en
  combates de jugadores con solo dos personas en la sala, cuando el rival también usa la v18 o posterior en Saltar. Los dos
  avanzan a la vez cuando ambos terminan de cargar.
No hay garantía oficial de que se permita jugar en línea con un mod instalado. Si tienes dudas, quítalo antes.
Durante el combate, F4 alterna: oculta el gráfico de abajo a la derecha > oculta todo > muestra todo.

== Con DXVK, ReShade y similares ==
Si la carpeta ya tiene otra d3d9.dll, install.bat ofrece cambiarle el nombre a d3d9_chain.dll y usar las dos.
No es seguro que funcione cualquier combinación. Si la tuya no funciona, quita este mod.

== Problemas ==
- p4u2im.log, en la carpeta del juego, dice qué pasó.
- El antivirus puede poner d3d9.dll en cuarentena (es una DLL sin firma que se engancha al juego). Si el mod deja de
  funcionar de repente, mira la cuarentena. Restáuralo solo si confías en el origen del archivo.
- Si los ajustes quedan mal, borra p4u2im.ini. Se crea de nuevo en el siguiente inicio.
- Si el juego se cierra al cambiar la música, añade estas dos líneas a p4u2im.ini: [tools] y bgm_live = false
