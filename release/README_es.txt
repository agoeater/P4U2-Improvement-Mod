P4U2 Improvement Mod  v25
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
Cuando sale una versión nueva, el mod avisa en el menú principal y puede abrir la página de publicación en el navegador. Nunca
descarga ni reemplaza archivos (se ha quitado la actualización dentro del juego de la v18 a la v24). Para avisar, consulta el
número de versión en GitHub en cada inicio. Solo envía una petición web normal, nunca tus ajustes ni registros.
Para desactivarlo: TAB > "Actualización" > "Comprobar al iniciar".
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
Mientras está en pausa con F8, una barra abajo muestra las teclas para reanudar y avanzar.
Con mando o arcade stick, pausa el juego en Entrenamiento o en una repetición y pulsa SELECT (BACK) para abrir los
menús. Púlsalo otra vez para pasar de uno a otro.
Cierra un menú con Esc (START en el mando) o con la misma tecla que lo abrió. En Acciones del muñeco, B / Backspace quita la acción.
Las herramientas (TAB) se abren en cualquier lugar, también en menús y combates, y muestran solo lo que funciona ahí.
Estas teclas no llegan al juego (por defecto el juego también usa TAB como START; cámbialo en [keys] si lo necesitas).

== Funciones ==
- Hitboxes, medidor de frames, ventaja, daño y reducción de combo (Entrenamiento, repeticiones, versus sin conexión)
- El medidor de frames se detiene cuando ambos jugadores pueden actuar de nuevo y muestra los frames de cada parte. En TAB >
  "Frames" puedes volver al desplazamiento continuo.
- Cambiar personaje, color, Persona, gafas, escenario y música sin salir de Entrenamiento, con vista previa
- Acciones del muñeco: golpes al levantarse, tras bloquear y tras recibir un golpe, incluidos los Burst
- Hitboxes: en TAB > "Hitboxes", pulsa Enter para mostrar u ocultar por separado hurtboxes, cajas de ataque, cajas de
  colisión, alcance de agarre, la cruz en los pies y cada lado (1P, 2P). También puedes cambiar el borde y la opacidad.
  Las hurtboxes azules son invencibles solo a algunos ataques, con la marca Cabeza, Pie, Pecho o Proy.
- Practicar retardo: en TAB > "Practicar retardo", tus controles en Entrenamiento se retrasan de 1 a 6 fotogramas (en línea
  son 3 por defecto). Solo funciona en Entrenamiento.
- Herramientas: pausa y avance de frame, estados guardados (4), guardar y editar grabaciones del muñeco, retroceder una
  repetición y tomar el control desde cualquier punto, ocultar la barra de vida, música, editor de colores, botones,
  V-Sync, reiniciar el juego
- Saltar la pantalla de versus con un botón (sin conexión y repeticiones)
- Evolución de tu grado, color y PSR en línea, además de ping y rollback durante los combates
- Empezar el entrenamiento desde el título, el menú principal (también después de abrir NETWORK) o la selección de personaje del entrenamiento: pulsa HOME, elige personajes, escenario,
  música y el lado a controlar (1P o 2P) y empieza directamente. Recuerda la última configuración, así que basta con
  HOME y confirmar. La primera vez, entra una vez en Entrenamiento de la forma normal.
- La línea de reducción también muestra la tasa de combo de cada personaje, el tipo Sombra (90%) y al rival despierto
  (62.5%)
Las imágenes del menú HOME se crean con los archivos de tu propio juego la primera vez que lo abres.

== Paletas (archivos de color hechos por ti) ==
- La carpeta del juego tiene p4u2im_palettes, con una carpeta por personaje. Pon ahí los archivos .p4pl.
- Para usar una: TAB > Color > "Paleta" y elígela con izquierda/derecha. Se aplica al número de color
  actual.
- Para crear una: cambia los colores en la misma pantalla y elige "Exportar". Obtienes un solo archivo .p4pl que puedes
  compartir. Izquierda/derecha cambia el valor del color de 1 en 1, y LB/RB de 10 en 10. Mantén pulsado para seguir.
- También sirven los .hpl: nombre_00.hpl es el personaje, _01 la Persona, _02 a _07 los efectos.
- Los .cfpl de BBCF no sirven (personajes y orden de colores distintos).
- Fuera de un combate, elige antes el personaje y el número de color. Los colores también se
  ven en línea (solo en tu pantalla; "En línea" en la misma pantalla lo desactiva).
- Los cut-ins (supers, Despertar, Instant Kill, etc.) usan los mismos colores. El juego los pinta mientras carga el combate; si
  cambias los colores durante el combate, los cut-ins cambian la próxima vez que se cargue uno.

== Tu propia música ==
- TAB > "Añadir música" abre una ventana para elegir los archivos (.mp3, .m4a, .aac, .wav, .wma o .flac, varios a la vez).
- Se copian a la carpeta p4u2im_music y salen después de las canciones del juego en "Música". Donde se puede cambiar la
  música, empieza a sonar enseguida. También puedes poner archivos en esa carpeta y volver a abrir TAB. Para quitarlos,
  bórralos de ahí.
- También puedes añadir música en la pantalla de título y en el menú principal.
- La canción que elijas en el entrenamiento se recuerda y suena cada vez que entras. También puedes elegirla en HOME >
  "Música". Para quitarla, elige una canción del juego.
- Para combates en línea, usa "Música online".
- Hasta 20 minutos por canción. El volumen se ajusta al de la música del juego, se repiten desde el principio y les
  afecta el volumen de BGM del juego.
- Solo las oyes tú. Al rival no se le envía ni el archivo ni el nombre.

== En línea ==
En los combates en línea, el mod solo cambia los colores que ves y la música que oyes. La duración de la pantalla versus, el
retardo de entrada, la revancha automática y los valores del personaje en el entrenamiento en línea solo cambian si los activas abajo.
- Compartir: con un rival que tiene el mismo mod, se intercambian los colores y la "Música online" elegida en TAB. Si ambos
  eligieron, suena la del jugador 1. Desde la v22, si ambos tienen la v22, también se envían los colores que pusiste
  cambiando archivos del juego. Las canciones que no tienes no suenan. En TAB puedes dejar solo colores o apagarlo.
- Para ello, el mod envía al rival un único mensaje corto que dice que usas el mod. Su ID de Steam solo sirve de dirección;
  su ID nunca se muestra y su nombre nunca se guarda. Con "Compartir" en No y "Pantalla versus" en Mostrar, "Retardo de entrada" por defecto
  "Revancha" en No usar, "Práctica: personaje" por defecto y "Con este mod" desactivado, no se envía nada.
- Pantalla versus (apagado por defecto, experimental): elige Saltar en TAB para saltarla automáticamente. Solo funciona en
  combates de jugadores con solo dos personas en la sala, cuando el rival también usa la v18 o posterior en Saltar. Los dos
  avanzan a la vez cuando ambos terminan de cargar.
- Retardo de entrada (por defecto el del juego, experimental): el juego usa siempre 3 fotogramas, sea cual sea la conexión. En
  TAB puedes elegir de 0 a 6. Solo funciona en combates de jugadores con solo dos personas en la sala, cuando el rival también
  eligió un valor con la v20 o posterior. Ambos usan el valor mayor. Elígelo antes de salir de la selección de personaje. Un
  valor menor responde antes, pero da más rollback a los dos.
  Regla práctica: 1 fotograma por cada 60 ms de ping (60 ms = 1, 120 ms = 2, 180 ms = 3). Si notas rollback, sube uno más.
- Revancha (apagado por defecto, experimental): con "Preguntar tras el combate" en TAB, la pantalla de resultados pregunta
  "¿Revancha?". Solo funciona en combates de jugadores con solo dos personas en la sala, cuando el rival también lo tiene activado
  con la v20 o posterior. Si ambos eligen "Sí", el mod avanza la pantalla de resultados, marca "listo" en la sala y confirma el
  mismo personaje y color en la selección, detrás de una pantalla de "Revancha". Elige "Sí, y guardar la repetición" para
  conservarla ("Sí" sola no la guarda). Confirmar y Cancelar son los mismos botones que en los menús del juego. Para tomar el
  control, pulsa Cancelar en la sala o en la selección de personaje. No funciona en
  combates clasificatorios ni en salas con tres o más personas.
- Práctica: personaje (por defecto el del juego, experimental): al activar los ajustes por personaje en el entrenamiento en línea,
  el juego usa valores fijos (por ejemplo, 55 puntos para Junpei). En TAB > "Práctica: personaje" eliges los valores de tu
  personaje. Solo funciona en combates de jugadores con solo dos personas en la sala, cuando el otro jugador también usa la v22 o
  posterior con "Elegir valores" activado. Él o ella elige los de su personaje. Elige antes de la selección de personaje y activa
  también los ajustes por personaje en las opciones de entrenamiento del juego. Si no se aplican, el panel de arriba a la
  izquierda dice por qué.
- Con este mod (activado por defecto, experimental): en las salas de combate de jugadores, el panel de arriba a la izquierda (F1) y TAB
  muestran los nombres de quienes tienen este mod. Para saberlo, el mod envía a todos en la sala, incluidos los espectadores, un
  mensaje corto que dice que lo usas, así que ellos también lo ven. Necesitan la v21 o posterior con esta opción activada (quienes
  tienen de la v18 a la v20 aparecen cuando juegas con ellos). Los nombres solo se muestran; no se guardan ni se envían. Desactiva
  "Con este mod" en TAB para no enviar tampoco el mensaje.
- Aviso de entrada (activado por defecto, experimental): cuando alguien entra en la sala durante un combate de jugadores, su
  nombre y su ping con el anfitrión aparecen unos segundos en la parte superior (el ping contigo, si eres el anfitrión). El mod
  solo lee valores que el juego ya tiene y no afecta al combate. El nombre solo se muestra; nunca se guarda ni se envía. Se
  desactiva con "Aviso de entrada" en TAB.
- Inicio de sesión (apagado por defecto): elige Sí en "Inicio de sesión" en TAB y el mod inicia sesión en la red una vez, cuando
  llegas al menú principal después de abrir el juego.
- Clasificatoria (apagado por defecto, experimental): en TAB > "Clasificatoria", elige personaje, color, navegador, condiciones de
  búsqueda, etc. Con "Al iniciar", el mod se inscribe en la clasificatoria tras el inicio de sesión, después de una cuenta atrás de
  5 segundos. Cualquier botón la detiene. También puedes inscribirte al momento desde la misma pantalla.
  Ya inscrito, pulsa HOME en el menú de clasificatoria para cambiar tu selección y volver a entrar sin pasar por la selección de
  personaje (el mod cancela la inscripción y entra de nuevo). No funciona una vez encontrado un rival, y no hace nada durante los combates.
No hay garantía oficial de que se permita jugar en línea con un mod instalado. Si tienes dudas, quítalo antes.
Durante el combate, F4 alterna: oculta el gráfico de abajo a la derecha > oculta todo > muestra todo.

== Con DXVK, ReShade y similares ==
Si la carpeta ya tiene otra d3d9.dll, install.bat ofrece cambiarle el nombre a d3d9_chain.dll y usar las dos.
No es seguro que funcione cualquier combinación. Si la tuya no funciona, quita este mod.

== Problemas ==
- p4u2im.log, en la carpeta del juego, dice qué pasó.
- Si el juego va a tirones, p4u2im_perf.csv y p4u2im_slow.csv muestran si la causa es la conexión, el juego o el mod
  (se escriben tras cada combate, sin nombres, nunca se envían).
- El antivirus puede poner d3d9.dll en cuarentena (es una DLL sin firma que se engancha al juego). Si el mod deja de
  funcionar de repente, mira la cuarentena. Restáuralo solo si confías en el origen del archivo.
- Si los ajustes quedan mal, borra p4u2im.ini. Se crea de nuevo en el siguiente inicio.
- Si el juego se cierra al cambiar la música, añade estas dos líneas a p4u2im.ini: [tools] y bgm_live = false
